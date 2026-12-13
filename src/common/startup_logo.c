/*
 * Velocity9x's leading 9, in the coordinates of logo/velocity9x-logo-concept.png.
 * The CPU rotates and lights the mesh. The render interface rasterizes
 * the projected triangles with the same RGB path as untextured Glide draws.
 * Back-to-front order also works when grSstWinOpen asked for no aux buffer.
 */
#include "velocity9x/startup_logo.h"
#include "velocity9x/color_channel.h"

typedef struct splash_point {
    int x, y;
    int inset_x, inset_y;
} SPLASH_POINT;

/* Clockwise outline, then counter-clockwise hole. The second contour on
 * each ring is the top of the bevel, six units above the shoulder. */
static const SPLASH_POINT rim[] = {
    {428,324,429,330}, {580,324,571,330}, {512,502,507,497},
    {257,609,306,582}, {460,471,480,465}, {356,471,357,465},
    {339,464,344,459}, {330,447,336,446}, {331,437,337,438},
    {368,358,373,362}, {401,333,404,338},
    {430,372,428,366}, {419,377,415,372}, {399,417,392,417},
    {402,422,399,428}, {483,422,487,428}, {507,372,517,366}
};

static const v9x_u8 face[][3] = {
    {0,1,16}, {0,16,11}, {1,2,15}, {1,15,16}, {2,4,15}, {2,3,4},
    {4,5,14}, {4,14,15}, {5,6,14}, {6,7,13}, {6,13,14},
    {7,8,13}, {8,9,12}, {8,12,13}, {9,10,12}, {10,0,11}, {10,11,12}
};

#define RIM_COUNT (sizeof(rim) / sizeof(rim[0]))
typedef char v9x_logo_rim_check[
    sizeof(((V9X_STARTUP_LOGO *)0)->rings[0]) ==
        RIM_COUNT * sizeof(V9X_R3D_ABI_VERTEX) ? 1 : -1];
typedef struct splash_pose {
    float x, y, scale;
    float sine, cosine;
    float fade, sweep;
} SPLASH_POSE;

static float ramp(float t)
{
    if (t < 0.0f) {
        return 0.0f;
    }
    if (t > 1.0f) {
        return 1.0f;
    }
    return t * t * (3.0f - 2.0f * t);
}

static v9x_u32 rgb(float r, float g, float b, float fade)
{
    return 0xFF000000ul | (v9x_channel_byte(r * fade) << 16) |
           (v9x_channel_byte(g * fade) << 8) | v9x_channel_byte(b * fade);
}

static void vertex(V9X_R3D_ABI_VERTEX *v, float x, float y, float z,
                   v9x_u32 color)
{
    v->sx = x;
    v->sy = y;
    v->sz = z;
    v->rhw = 1.0f;
    v->color = color;
    v->specular = 0xFF000000ul;
    v->tu = 0.0f;
    v->tv = 0.0f;
}

static void triangle(V9X_STARTUP_LOGO *frame, const V9X_R3D_ABI_VERTEX *a,
                     const V9X_R3D_ABI_VERTEX *b, const V9X_R3D_ABI_VERTEX *c)
{
    V9X_R3D_ABI_VERTEX *out;

    if (frame->triangles >= V9X_STARTUP_LOGO_MAX) {
        return;
    }
    out = frame->vertices + 3u * frame->triangles++;
    out[0] = *a;
    out[1] = *b;
    out[2] = *c;
}

static void quad(V9X_STARTUP_LOGO *frame, const V9X_R3D_ABI_VERTEX *a,
                 const V9X_R3D_ABI_VERTEX *b, const V9X_R3D_ABI_VERTEX *c,
                 const V9X_R3D_ABI_VERTEX *d)
{
    triangle(frame, a, b, c);
    triangle(frame, a, c, d);
}

static void project(const SPLASH_POSE *p, V9X_R3D_ABI_VERTEX *v,
                    float x, float y, float z, v9x_u32 color)
{
    float u = x - 430.0f;
    float depth = z * p->cosine - u * p->sine;

    vertex(v, p->x + p->scale * (u * p->cosine + z * p->sine),
           p->y + p->scale * (y - 454.0f), 0.5f - depth / 512.0f, color);
}

static void model(V9X_STARTUP_LOGO *frame, const SPLASH_POSE *p)
{
    V9X_R3D_ABI_VERTEX *cap = frame->rings[0];
    V9X_R3D_ABI_VERTEX *edge = frame->rings[1];
    V9X_R3D_ABI_VERTEX *back = frame->rings[2];
    unsigned int i, j;

    for (i = 0u; i < RIM_COUNT; ++i) {
        const SPLASH_POINT *r = rim + i;
        float k = (float)(609 - r->y) / 285.0f;
        float line = (float)(r->x - 430) + 0.44f * (float)(r->y - 454);
        float distance = (line - p->sweep) / 80.0f;
        float shine = 182.0f * ramp(1.0f - distance * distance);
        float light = 0.56f + 0.44f * p->cosine;

        project(p, &back[i], (float)r->x, (float)r->y, -24.0f,
                rgb(63.0f + 55.0f * k, 14.0f * k, 2.0f, p->fade));
        project(p, &edge[i], (float)r->x, (float)r->y, 18.0f,
                rgb(166.0f + 68.0f * k, 22.0f + 40.0f * k, 3.0f, p->fade));
        project(p, &cap[i], (float)r->inset_x, (float)r->inset_y, 24.0f,
                rgb(225.0f + k * 47.0f + shine, 38.0f + 125.0f * k * k + shine,
                    2.0f + k * 9.0f + shine, light * p->fade));
    }
    /* With only yaw, the sign of dy selects the visible extrusion walls.
     * The hole's opposite winding selects the interior wall. */
    for (i = 0u; i < RIM_COUNT; ++i) {
        j = i == 10u ? 0u : (i + 1u == RIM_COUNT ? 11u : i + 1u);
        if ((float)(rim[j].y - rim[i].y) * p->sine < 0.0f) {
            quad(frame, &back[i], &back[j], &edge[j], &edge[i]);
        }
    }
    for (i = 0u; i < RIM_COUNT; ++i) {
        V9X_R3D_ABI_VERTEX a, b, c, d;
        int dx, dy;

        j = i == 10u ? 0u : (i + 1u == RIM_COUNT ? 11u : i + 1u);
        a = edge[i];
        b = edge[j];
        c = cap[j];
        d = cap[i];
        if ((b.sx - a.sx) * (d.sy - a.sy) <= (d.sx - a.sx) * (b.sy - a.sy)) {
            continue;
        }
        dx = rim[j].x - rim[i].x;
        dy = rim[j].y - rim[i].y;
        if (dx > dy) {
            a.color = b.color = rgb(255.0f, 199.0f, 75.0f, p->fade);
            c.color = d.color = rgb(255.0f, 247.0f, 186.0f, p->fade);
        } else {
            c.color = d.color = rgb(255.0f, 100.0f, 6.0f, p->fade);
        }
        quad(frame, &a, &b, &c, &d);
    }
    for (i = 0u; i < sizeof(face) / sizeof(face[0]); ++i) {
        triangle(frame, &cap[face[i][0]], &cap[face[i][1]], &cap[face[i][2]]);
    }
}

/* Speed lines grow out behind the turning 9. Their coordinates stay in
 * the plane of the screen, independent of the angle of the solid. */
static void trails(V9X_STARTUP_LOGO *frame, const SPLASH_POSE *p, float ms)
{
    static const int fins[][9] = {
        {302,345,368,345,363,355,178,204,225},
        {213,367,359,354,344,385,150,179,205},
        {146,409,340,389,321,429,191,220,237},
        {221,453,316,436,333,476,0,222,221},
        {221,453,333,476,404,490,0,175,193},
        {123,513,391,496,349,534,125,53,252}
    };
    unsigned int i;
    V9X_R3D_ABI_VERTEX a, b, c, d;

    for (i = 0u; i < sizeof(fins) / sizeof(fins[0]); ++i) {
        const int *f = fins[i];
        /* The two triangles of the teal fin share their arrival time. */
        float t = ramp((ms - 510.0f - 32.0f * (float)(i == 4u ? 3u : i)) / 340.0f);
        float fade = p->fade * t;
        float x = p->x - p->scale * (430.0f + 80.0f * (1.0f - t));
        float y = p->y - p->scale * 454.0f;
        if (t > 0.0f) {
            vertex(&a, x + p->scale * f[0], y + p->scale * f[1], 0.9f,
                   rgb((float)f[6], (float)f[7], (float)f[8], fade * 0.55f));
            vertex(&b, x + p->scale * f[2], y + p->scale * f[3], 0.9f,
                   rgb((float)f[6], (float)f[7], (float)f[8], fade));
            vertex(&c, x + p->scale * f[4], y + p->scale * f[5], 0.9f,
                   rgb((float)f[6], (float)f[7], (float)f[8], fade * 0.38f));
            triangle(frame, &a, &b, &c);
        }
    }
    for (i = 0u; i < 5u; ++i) {
        float t = ramp((ms - 770.0f - 38.0f * (float)i) / 220.0f);
        float x = p->x + p->scale * (-369.0f + 33.0f * (float)i);
        float y = p->y + p->scale * (i % 2u ? 13.0f : -11.0f);
        float w = p->scale * (22.0f - 1.5f * (float)i) * t;
        v9x_u32 color = i % 2u ? rgb(118, 45, 234, p->fade * t) :
                                  rgb(0, 198, 211, p->fade * t);
        if (t > 0.0f) {
            vertex(&a, x + w * 0.15f, y, 0.9f, color);
            vertex(&b, x + w * 1.15f, y, 0.9f, color);
            vertex(&c, x + w, y + w, 0.9f, color);
            vertex(&d, x, y + w, 0.9f, color);
            quad(frame, &a, &b, &c, &d);
        }
    }
}

static void glint(V9X_STARTUP_LOGO *frame, const SPLASH_POSE *p, float ms)
{
    V9X_R3D_ABI_VERTEX a, b, c, d;
    float t = (ms - 1290.0f) / 104.0f;
    float size = p->scale * ramp(1.0f - t * t);
    unsigned int i;

    if (size > 0.0f) {
        project(p, &a, 580, 324, 18, 0xFFFFFFFFul);
        for (i = 0u; i < 2u; ++i) {
            float w = size * (i == 0u ? 46.0f : 3.0f);
            float h = size * (i == 0u ? 3.0f : 28.0f);
            v9x_u32 tip = 0xFFB86615ul;
            v9x_u32 side = i == 0u ? tip : a.color;
            v9x_u32 end = i == 0u ? a.color : tip;
            float x = a.sx, y = a.sy;
            vertex(&b, x + w, y, 0, side);
            vertex(&c, x, y + h, 0, end);
            vertex(&d, x - w, y, 0, side);
            triangle(frame, &b, &c, &d);
            c.sy = y - h;
            triangle(frame, &d, &c, &b);
        }
    }
}

void v9x_startup_logo_frame(V9X_STARTUP_LOGO *frame, v9x_u32 width,
                            v9x_u32 height, v9x_u32 elapsed_ms)
{
    SPLASH_POSE pose;
    V9X_R3D_ABI_VERTEX a, b, c, d;
    float w = (float)width;
    float h = (float)height;
    float ms = (float)elapsed_ms;
    float turn, settle, half;

    frame->triangles = 0u;
    vertex(&a, 0, 0, 1, 0xFF000000ul);
    vertex(&b, w, 0, 1, 0xFF000000ul);
    vertex(&c, w, h, 1, 0xFF000000ul);
    vertex(&d, 0, h, 1, 0xFF000000ul);
    quad(frame, &a, &b, &c, &d);
    if (elapsed_ms == 0ul || elapsed_ms >= V9X_STARTUP_LOGO_MS) {
        return;
    }
    /* Interpolate tan(yaw / 2). The half-angle identity keeps the
     * rotation orthonormal without linking trigonometry into either DLL. */
    turn = ramp(ms / 780.0f);
    settle = ramp((ms - 780.0f) / 360.0f);
    half = -0.97f + 1.06f * turn - 0.125f * settle;
    pose.sine = 2.0f * half / (1.0f + half * half);
    pose.cosine = (1.0f - half * half) / (1.0f + half * half);
    pose.scale = (w < h * 1.333333f ? w / 640.0f : h / 480.0f) *
                 (0.38f + 0.52f * ramp(ms / 450.0f) -
                  0.17f * ramp((ms - 450.0f) / 360.0f));
    pose.x = w * 0.5f + pose.scale * (-22.0f + 116.0f *
             ramp((ms - 450.0f) / 460.0f) - 180.0f * (1.0f - ramp(ms / 480.0f)));
    pose.y = h * 0.5f + pose.scale * (5.0f + 60.0f * (1.0f - turn));
    pose.fade = ramp(ms / 115.0f) * ramp(((float)V9X_STARTUP_LOGO_MS - ms) / 240.0f);
    pose.sweep = -260.0f + 0.76f * (ms - 830.0f);
    trails(frame, &pose, ms);
    model(frame, &pose);
    glint(frame, &pose, ms);
}

int v9x_startup_logo_draw(const V9X_STARTUP_LOGO *frame,
                          V9X_R3D_ABI_DRAW *draw, V9X_R3D_DRAW_FN submit,
                          v9x_u32 width, v9x_u32 height)
{
    V9X_R3D_ABI_OUTCOME outcome;
    v9x_u32 first = 0ul;

    draw->struct_bytes = sizeof(*draw);
    draw->state.src_blend = 2ul; /* D3DBLEND_ONE */
    draw->state.dst_blend = 1ul; /* D3DBLEND_ZERO */
    draw->state.write_mask = V9X_R3D_ABI_WRITE_RGB;
    draw->state.scissor_right = width;
    draw->state.scissor_bottom = height;
    while (first < frame->triangles) {
        draw->vertices = frame->vertices + first * 3ul;
        draw->triangle_count = frame->triangles - first;
        if (draw->triangle_count > V9X_R3D_ABI_BATCH_MAX) {
            draw->triangle_count = V9X_R3D_ABI_BATCH_MAX;
        }
        if (submit(draw, &outcome) != V9X_R3D_RESULT_OK) {
            return 0;
        }
        first += draw->triangle_count;
    }
    return 1;
}
