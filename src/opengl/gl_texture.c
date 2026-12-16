/*
 * Texture objects and images (gl_texture.h). Pure; storage through the
 * allocator the context was given. No C runtime, so copies and zeroing are
 * byte loops and no float-to-integer cast appears (the environment colour
 * goes through gl_state's rounding by way of an integer scale).
 */
#include "gl_texture.h"

#define V9X_GL_TEXTURE_GROW 32ul

/* A texture matrix stack per unit (gl_matrix.h): the two counts must
 * agree, or a unit would have no stack. Fails to compile if not. */
typedef char v9x_gl_tex_matrix_units_agree
    [(V9X_GL_TEXTURE_UNITS == V9X_GL_MATRIX_TEXTURE_UNITS) ? 1 : -1];

/* A word at a time and then the odd bytes: a describe per polygon zeroed
 * its 48-byte output a byte at a time (2026-10-01). */
static void v9x_gl_tex_zero(void *memory, v9x_u32 bytes)
{
    v9x_u32 *word = (v9x_u32 *)memory;
    v9x_u8 *cursor;

    for (; bytes >= 4ul; bytes -= 4ul) {
        *word++ = 0ul;
    }
    cursor = (v9x_u8 *)word;
    while (bytes-- != 0ul) {
        *cursor++ = 0u;
    }
}

static v9x_u32 v9x_gl_tex_byte(GLfloat value);

/* The combiner's initial state (ARB_texture_env_combine's state table):
 * MODULATE of the texture and the previous unit, the third argument the
 * constant, colour operands but the third's alpha, scales of one. */
static void v9x_gl_combine_defaults(V9X_GL_COMBINE *combine)
{
    unsigned int arg;

    combine->rgb = V9X_GL_MODULATE;
    combine->alpha = V9X_GL_MODULATE;
    combine->source_rgb[0] = V9X_GL_TEXTURE;
    combine->source_rgb[1] = V9X_GL_PREVIOUS_ARB;
    combine->source_rgb[2] = V9X_GL_CONSTANT_ARB;
    for (arg = 0u; arg < V9X_GL_COMBINE_ARGS; ++arg) {
        combine->source_alpha[arg] = combine->source_rgb[arg];
        combine->operand_rgb[arg] = V9X_GL_SRC_COLOR;
        combine->operand_alpha[arg] = V9X_GL_SRC_ALPHA;
    }
    combine->operand_rgb[2] = V9X_GL_SRC_ALPHA;
    combine->rgb_scale = 1.0f;
    combine->alpha_scale = 1.0f;
}

static void v9x_gl_texobj_defaults(V9X_GL_TEXOBJ *object, GLuint name)
{
    v9x_gl_tex_zero(object, sizeof(*object));
    object->name = name;
    object->in_use = 1;
    /* The initial state (table 6.x): mipmapped minification, linear
     * magnification, repeat on both axes. */
    object->min_filter = V9X_GL_NEAREST_MIPMAP_LINEAR;
    object->mag_filter = V9X_GL_LINEAR;
    object->wrap_s = V9X_GL_REPEAT;
    object->wrap_t = V9X_GL_REPEAT;
    object->max_level = V9X_GL_TEXTURE_MAX_LEVEL_DEFAULT;
}

void v9x_gl_textures_init(V9X_GL_TEXTURES *textures, V9X_GL_ALLOC_FN alloc,
                          V9X_GL_FREE_FN release)
{
    unsigned int i;
    unsigned int unit;

    textures->alloc = alloc;
    textures->release = release;
    textures->hw_release = 0;
    v9x_gl_texobj_defaults(&textures->default_object, 0u);
    textures->default_object.target = V9X_GL_TEXTURE_2D;
    v9x_gl_texobj_defaults(&textures->default_cube_object, 0u);
    textures->default_cube_object.target = V9X_GL_TEXTURE_CUBE_MAP_ARB;
    textures->objects = 0;
    textures->capacity = 0ul;
    textures->find_hint = 0ul;
    textures->next_name = 1u;
    for (unit = 0u; unit < V9X_GL_TEXTURE_UNITS; ++unit) {
        textures->units[unit].bound = 0u;
        textures->units[unit].env_mode = V9X_GL_MODULATE;
        for (i = 0u; i < 4u; ++i) {
            textures->units[unit].env_color[i] = 0.0f;
        }
        textures->units[unit].env_color_packed = 0ul;
        textures->units[unit].env_color_argb = 0ul;
        textures->units[unit].enabled = 0;
        v9x_gl_combine_defaults(&textures->units[unit].combine);
        textures->units[unit].bound_cube = 0u;
        textures->units[unit].cube_enabled = 0;
        textures->units[unit].gen_enabled = 0ul;
    }
    textures->active = 0ul;
    textures->unpack_alignment = 4;
    textures->unpack_swap_bytes = 0;
    textures->unpack_row_length = 0;
    textures->unpack_skip_rows = 0;
    textures->unpack_skip_pixels = 0;
    for (i = 0u; i < 6u; ++i) {
        textures->pack[i] = i == 5u ? 4 : 0;
    }
    for (i = 0u; i < V9X_GL_TEXTURE_LEVELS; ++i) {
        textures->proxy[i].width = 0ul;
        textures->proxy[i].height = 0ul;
        textures->proxy[i].base_format = 0u;
    }
    textures->size_max = V9X_GL_TEXTURE_SIZE_MAX;
}

void v9x_gl_textures_set_size_max(V9X_GL_TEXTURES *textures,
                                  v9x_u32 size_max)
{
    if (size_max != 0ul) {
        textures->size_max = size_max < V9X_GL_TEXTURE_SIZE_MAX
            ? size_max : V9X_GL_TEXTURE_SIZE_MAX;
    }
}

/* The ICD's copy of the images, through its hook. */
static void v9x_gl_texobj_free_hw(V9X_GL_TEXTURES *textures,
                                  V9X_GL_TEXOBJ *object)
{
    if (object->hw != 0 && textures->hw_release != 0) {
        textures->hw_release(object->hw);
    }
    object->hw = 0;
}

static void v9x_gl_texobj_free_levels(V9X_GL_TEXTURES *textures,
                                      V9X_GL_TEXOBJ *object)
{
    unsigned int level;

    v9x_gl_texobj_free_hw(textures, object);
    if (object->reduced != 0) {
        textures->release(object->reduced);
        object->reduced = 0;
    }

    for (level = 0u; level < V9X_GL_TEXTURE_LEVELS; ++level) {
        if (object->levels[level].texels != 0) {
            textures->release(object->levels[level].texels);
            object->levels[level].texels = 0;
        }
        object->levels[level].width = 0ul;
        object->levels[level].height = 0ul;
    }

    /* A cube's other five faces, and the array that holds them. */
    if (object->faces != 0) {
        for (level = 0u;
             level < (V9X_GL_CUBE_FACES - 1u) * V9X_GL_TEXTURE_LEVELS;
             ++level) {
            if (object->faces[level].texels != 0) {
                textures->release(object->faces[level].texels);
            }
        }
        textures->release(object->faces);
        object->faces = 0;
    }
}

void v9x_gl_textures_release(V9X_GL_TEXTURES *textures)
{
    v9x_u32 i;

    v9x_gl_texobj_free_levels(textures, &textures->default_object);
    v9x_gl_texobj_free_levels(textures, &textures->default_cube_object);
    for (i = 0ul; i < textures->capacity; ++i) {
        if (textures->objects[i].in_use) {
            v9x_gl_texobj_free_levels(textures, &textures->objects[i]);
        }
    }
    if (textures->objects != 0) {
        textures->release(textures->objects);
    }
    textures->objects = 0;
    textures->capacity = 0ul;
    for (i = 0ul; i < V9X_GL_TEXTURE_UNITS; ++i) {
        textures->units[i].bound = 0u;
        textures->units[i].bound_cube = 0u;
    }
}

/* The selected unit's binding. */
#define V9X_GL_TEX_SELECTED(textures) ((textures)->units[(textures)->active])

static V9X_GL_TEXOBJ *v9x_gl_texobj_find(V9X_GL_TEXTURES *textures,
                                         GLuint name)
{
    v9x_u32 i;

    if (name == 0u) {
        return &textures->default_object;
    }
    i = textures->find_hint;
    if (i < textures->capacity && textures->objects[i].in_use &&
        textures->objects[i].name == name) {
        return &textures->objects[i];
    }
    for (i = 0ul; i < textures->capacity; ++i) {
        if (textures->objects[i].in_use && textures->objects[i].name == name) {
            textures->find_hint = i;
            return &textures->objects[i];
        }
    }
    return 0;
}

/* The object a cube binding names: name 0 is the default cube, not the
 * default 2D texture (3.8.8 as ARB_texture_cube_map extends it). */
static V9X_GL_TEXOBJ *v9x_gl_texobj_find_cube(V9X_GL_TEXTURES *textures,
                                              GLuint name)
{
    if (name == 0u) {
        return &textures->default_cube_object;
    }
    return v9x_gl_texobj_find(textures, name);
}

/* A cube's storage for its other five faces, made on first need; zero
 * when the allocator refuses. */
static int v9x_gl_texobj_cube_storage(V9X_GL_TEXTURES *textures,
                                      V9X_GL_TEXOBJ *object)
{
    v9x_u32 bytes = (V9X_GL_CUBE_FACES - 1u) * V9X_GL_TEXTURE_LEVELS *
                    (v9x_u32)sizeof(V9X_GL_TEXLEVEL);

    if (object->faces != 0) {
        return 1;
    }
    object->faces = (V9X_GL_TEXLEVEL *)textures->alloc(bytes);
    if (object->faces == 0) {
        return 0;
    }
    v9x_gl_tex_zero(object->faces, bytes);
    return 1;
}

/* Face `face` (0-5) at `level`, or null for a face with no storage. */
static V9X_GL_TEXLEVEL *v9x_gl_texobj_level(V9X_GL_TEXOBJ *object,
                                            unsigned int face,
                                            unsigned int level)
{
    if (face == 0u) {
        return &object->levels[level];
    }
    if (object->faces == 0 || face >= V9X_GL_CUBE_FACES) {
        return 0;
    }
    return &object->faces[(face - 1u) * V9X_GL_TEXTURE_LEVELS + level];
}

/* A free slot, the table grown when there is none. Null when the
 * allocator refuses. */
static V9X_GL_TEXOBJ *v9x_gl_texobj_slot(V9X_GL_TEXTURES *textures)
{
    V9X_GL_TEXOBJ *grown;
    v9x_u32 i;
    v9x_u32 capacity;

    for (i = 0ul; i < textures->capacity; ++i) {
        if (!textures->objects[i].in_use) {
            return &textures->objects[i];
        }
    }
    capacity = textures->capacity + V9X_GL_TEXTURE_GROW;
    grown = (V9X_GL_TEXOBJ *)textures->alloc(capacity *
                                             sizeof(V9X_GL_TEXOBJ));
    if (grown == 0) {
        return 0;
    }
    v9x_gl_tex_zero(grown, capacity * sizeof(V9X_GL_TEXOBJ));
    for (i = 0ul; i < textures->capacity * sizeof(V9X_GL_TEXOBJ); ++i) {
        ((v9x_u8 *)grown)[i] = ((const v9x_u8 *)textures->objects)[i];
    }
    if (textures->objects != 0) {
        textures->release(textures->objects);
    }
    textures->objects = grown;
    i = textures->capacity;
    textures->capacity = capacity;
    return &textures->objects[i];
}

static int v9x_gl_tex_allowed(V9X_GL_STATE *state)
{
    if (state->in_begin) {
        v9x_gl_state_error(state, V9X_GL_INVALID_OPERATION);
        return 0;
    }
    return 1;
}

/*
 * The selected unit's object for `target`, and in *face the cube face an
 * image target names (0 for TEXTURE_2D). Parameter calls (`image` zero)
 * take TEXTURE_2D and TEXTURE_CUBE_MAP; image calls take TEXTURE_2D and
 * the six faces. Anything else is INVALID_ENUM, recorded, and null; the
 * proxy is its callers' to handle. TEXTURE_1D is a legal GL 1.1 target
 * that is not implemented yet.
 */
static V9X_GL_TEXOBJ *v9x_gl_tex_target(V9X_GL_STATE *state,
                                        V9X_GL_TEXTURES *textures,
                                        GLenum target, int image,
                                        unsigned int *face)
{
    *face = 0u;
    if (target == V9X_GL_TEXTURE_2D) {
        return v9x_gl_texobj_find(textures,
                                  V9X_GL_TEX_SELECTED(textures).bound);
    }
    if (!image && target == V9X_GL_TEXTURE_CUBE_MAP_ARB) {
        return v9x_gl_texobj_find_cube(
            textures, V9X_GL_TEX_SELECTED(textures).bound_cube);
    }
    if (image && target >= V9X_GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB &&
        target <= V9X_GL_TEXTURE_CUBE_MAP_NEGATIVE_Z_ARB) {
        *face = (unsigned int)(target -
                               V9X_GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB);
        return v9x_gl_texobj_find_cube(
            textures, V9X_GL_TEX_SELECTED(textures).bound_cube);
    }
    v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
    return 0;
}

void v9x_gl_tex_gen(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                    GLsizei n, GLuint *names)
{
    GLsizei i;

    if (!v9x_gl_tex_allowed(state)) {
        return;
    }
    if (n < 0) {
        v9x_gl_state_error(state, V9X_GL_INVALID_VALUE);
        return;
    }
    for (i = 0; i < n; ++i) {
        while (textures->next_name == 0u ||
               v9x_gl_texobj_find(textures, textures->next_name) != 0) {
            ++textures->next_name;
        }
        names[i] = textures->next_name++;
    }
}

void v9x_gl_tex_delete(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                       GLsizei n, const GLuint *names)
{
    GLsizei i;

    if (!v9x_gl_tex_allowed(state)) {
        return;
    }
    if (n < 0) {
        v9x_gl_state_error(state, V9X_GL_INVALID_VALUE);
        return;
    }
    for (i = 0; i < n; ++i) {
        V9X_GL_TEXOBJ *object;
        unsigned int unit;

        /* Zero and names that are not textures are silently ignored. */
        if (names[i] == 0u) {
            continue;
        }
        object = v9x_gl_texobj_find(textures, names[i]);
        if (object == 0) {
            continue;
        }
        v9x_gl_texobj_free_levels(textures, object);
        object->in_use = 0;
        /* Every unit bound to it reverts to the default (3.8.8). */
        for (unit = 0u; unit < V9X_GL_TEXTURE_UNITS; ++unit) {
            if (textures->units[unit].bound == names[i]) {
                textures->units[unit].bound = 0u;
            }
            if (textures->units[unit].bound_cube == names[i]) {
                textures->units[unit].bound_cube = 0u;
            }
        }
    }
}

GLboolean v9x_gl_tex_is(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                        GLuint name)
{
    if (!v9x_gl_tex_allowed(state)) {
        return 0;
    }
    return name != 0u && v9x_gl_texobj_find(textures, name) != 0 ? 1 : 0;
}

void v9x_gl_tex_bind(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                     GLenum target, GLuint name)
{
    V9X_GL_TEXOBJ *object;
    int cube = target == V9X_GL_TEXTURE_CUBE_MAP_ARB;

    if (!v9x_gl_tex_allowed(state)) {
        return;
    }
    /* TEXTURE_1D is a legal target in GL 1.1 and is not implemented yet;
     * refusing it names that honestly rather than binding nothing. */
    if (target != V9X_GL_TEXTURE_2D && !cube) {
        v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
        return;
    }
    object = cube ? v9x_gl_texobj_find_cube(textures, name)
                  : v9x_gl_texobj_find(textures, name);
    if (object == 0) {
        object = v9x_gl_texobj_slot(textures);
        if (object == 0) {
            v9x_gl_state_error(state, V9X_GL_OUT_OF_MEMORY);
            return;
        }
        v9x_gl_texobj_defaults(object, name);
    }
    /* A name is a 2D texture or a cube from its first binding on. */
    if (object->target != 0u && object->target != target) {
        v9x_gl_state_error(state, V9X_GL_INVALID_OPERATION);
        return;
    }
    if (cube && !v9x_gl_texobj_cube_storage(textures, object)) {
        v9x_gl_state_error(state, V9X_GL_OUT_OF_MEMORY);
        return;
    }
    object->target = target;
    if (cube) {
        V9X_GL_TEX_SELECTED(textures).bound_cube = name;
    } else {
        V9X_GL_TEX_SELECTED(textures).bound = name;
    }
}

static int v9x_gl_tex_filter_valid(GLint value, int mipmaps)
{
    if (value == (GLint)V9X_GL_NEAREST || value == (GLint)V9X_GL_LINEAR) {
        return 1;
    }
    return mipmaps && value >= (GLint)V9X_GL_NEAREST_MIPMAP_NEAREST &&
           value <= (GLint)V9X_GL_LINEAR_MIPMAP_LINEAR;
}

void v9x_gl_tex_parameter(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                          GLenum target, GLenum pname, GLint value)
{
    V9X_GL_TEXOBJ *object;
    unsigned int face;

    if (!v9x_gl_tex_allowed(state)) {
        return;
    }
    object = v9x_gl_tex_target(state, textures, target, 0, &face);
    if (object == 0) {
        return;
    }
    switch (pname) {
    case V9X_GL_TEXTURE_MIN_FILTER:
    case V9X_GL_TEXTURE_MAG_FILTER:
        if (!v9x_gl_tex_filter_valid(value,
                                     pname == V9X_GL_TEXTURE_MIN_FILTER)) {
            v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
            return;
        }
        if (pname == V9X_GL_TEXTURE_MIN_FILTER) {
            object->min_filter = (GLenum)value;
        } else {
            object->mag_filter = (GLenum)value;
        }
        return;
    case V9X_GL_TEXTURE_WRAP_S:
    case V9X_GL_TEXTURE_WRAP_T:
        if (value != (GLint)V9X_GL_CLAMP && value != (GLint)V9X_GL_REPEAT) {
            v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
            return;
        }
        if (pname == V9X_GL_TEXTURE_WRAP_S) {
            object->wrap_s = (GLenum)value;
        } else {
            object->wrap_t = (GLenum)value;
        }
        return;
    case V9X_GL_TEXTURE_MAX_LEVEL:
        if (value < 0) {
            v9x_gl_state_error(state, V9X_GL_INVALID_VALUE);
            return;
        }
        object->max_level = (v9x_u32)value;
        return;
    case 0x1004u:               /* TEXTURE_BORDER_COLOR: no borders yet */
    case 0x8066u:               /* TEXTURE_PRIORITY: residency is moot */
    case V9X_GL_TEXTURE_MIN_LOD:
    case V9X_GL_TEXTURE_MAX_LOD:
    case V9X_GL_TEXTURE_LOD_BIAS:
        /* Accepted and not kept: the engines take no LOD clamp or bias
         * from here, and the values programs set (0, the level count, 0)
         * change nothing a complete chain draws. */
        return;
    default:
        v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
        return;
    }
}

/* The enum among `allowed` that `value` names, or 0. The value arrives as
 * a float; it is compared against each enum rather than cast, since a
 * float-to-integer cast is a C runtime call the ICD does not link. Every
 * enum here is exact in a float. */
static GLenum v9x_gl_tex_env_enum(GLfloat value, const GLenum *allowed,
                                  unsigned int count)
{
    unsigned int i;

    for (i = 0u; i < count; ++i) {
        if (value == (GLfloat)allowed[i]) {
            return allowed[i];
        }
    }
    return 0u;
}

/*
 * One of ARB_texture_env_combine's names into the unit's combiner: 1 when
 * `pname` is one (set, or an error recorded), 0 when it is not. A rejected
 * value leaves the state as it was.
 */
static int v9x_gl_tex_env_combine(V9X_GL_STATE *state,
                                  V9X_GL_COMBINE *combine, GLenum pname,
                                  GLfloat value)
{
    /* COMBINE_RGB takes the first eight, the DOT3 pair being
     * ARB_texture_env_dot3's; COMBINE_ALPHA the first six. */
    static const GLenum functions[8] = {
        V9X_GL_REPLACE, V9X_GL_MODULATE, V9X_GL_ADD, V9X_GL_ADD_SIGNED_ARB,
        V9X_GL_INTERPOLATE_ARB, V9X_GL_SUBTRACT_ARB, V9X_GL_DOT3_RGB_ARB,
        V9X_GL_DOT3_RGBA_ARB
    };
    static const GLenum sources[4] = {
        V9X_GL_TEXTURE, V9X_GL_CONSTANT_ARB, V9X_GL_PRIMARY_COLOR_ARB,
        V9X_GL_PREVIOUS_ARB
    };
    /* The RGB operands take all four, the alpha ones the last two. */
    static const GLenum operands[4] = {
        V9X_GL_SRC_COLOR, V9X_GL_ONE_MINUS_SRC_COLOR, V9X_GL_SRC_ALPHA,
        V9X_GL_ONE_MINUS_SRC_ALPHA
    };
    GLenum *field = 0;
    GLenum chosen;

    if (pname == V9X_GL_RGB_SCALE_ARB || pname == V9X_GL_ALPHA_SCALE) {
        if (value != 1.0f && value != 2.0f && value != 4.0f) {
            v9x_gl_state_error(state, V9X_GL_INVALID_VALUE);
            return 1;
        }
        if (pname == V9X_GL_RGB_SCALE_ARB) {
            combine->rgb_scale = value;
        } else {
            combine->alpha_scale = value;
        }
        return 1;
    }

    if (pname == V9X_GL_COMBINE_RGB_ARB) {
        chosen = v9x_gl_tex_env_enum(value, functions, 8u);
        field = &combine->rgb;
    } else if (pname == V9X_GL_COMBINE_ALPHA_ARB) {
        chosen = v9x_gl_tex_env_enum(value, functions, 6u);
        field = &combine->alpha;
    } else if (pname >= V9X_GL_SOURCE0_RGB_ARB &&
               pname < V9X_GL_SOURCE0_RGB_ARB + V9X_GL_COMBINE_ARGS) {
        chosen = v9x_gl_tex_env_enum(value, sources, 4u);
        field = &combine->source_rgb[pname - V9X_GL_SOURCE0_RGB_ARB];
    } else if (pname >= V9X_GL_SOURCE0_ALPHA_ARB &&
               pname < V9X_GL_SOURCE0_ALPHA_ARB + V9X_GL_COMBINE_ARGS) {
        chosen = v9x_gl_tex_env_enum(value, sources, 4u);
        field = &combine->source_alpha[pname - V9X_GL_SOURCE0_ALPHA_ARB];
    } else if (pname >= V9X_GL_OPERAND0_RGB_ARB &&
               pname < V9X_GL_OPERAND0_RGB_ARB + V9X_GL_COMBINE_ARGS) {
        chosen = v9x_gl_tex_env_enum(value, operands, 4u);
        field = &combine->operand_rgb[pname - V9X_GL_OPERAND0_RGB_ARB];
    } else if (pname >= V9X_GL_OPERAND0_ALPHA_ARB &&
               pname < V9X_GL_OPERAND0_ALPHA_ARB + V9X_GL_COMBINE_ARGS) {
        chosen = v9x_gl_tex_env_enum(value, &operands[2], 2u);
        field = &combine->operand_alpha[pname - V9X_GL_OPERAND0_ALPHA_ARB];
    } else {
        return 0;
    }

    if (chosen == 0u) {
        v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
        return 1;
    }
    *field = chosen;
    return 1;
}

void v9x_gl_tex_env(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                    GLenum target, GLenum pname, const GLfloat *values)
{
    V9X_GL_TEXUNIT *unit = &V9X_GL_TEX_SELECTED(textures);
    unsigned int i;

    if (!v9x_gl_tex_allowed(state)) {
        return;
    }
    if (target != V9X_GL_TEXTURE_ENV) {
        v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
        return;
    }
    if (pname == V9X_GL_TEXTURE_ENV_MODE) {
        /* GL 1.1's four, and ARB_texture_env_combine's COMBINE. */
        static const GLenum modes[5] = {
            V9X_GL_MODULATE, V9X_GL_DECAL, V9X_GL_REPLACE, V9X_GL_BLEND_ENV,
            V9X_GL_COMBINE_ARB
        };
        GLenum mode = v9x_gl_tex_env_enum(values[0], modes, 5u);

        if (mode == 0u) {
            v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
            return;
        }
        unit->env_mode = mode;
        return;
    }
    if (v9x_gl_tex_env_combine(state, &unit->combine, pname, values[0])) {
        return;
    }
    if (pname == V9X_GL_TEXTURE_ENV_COLOR) {
        for (i = 0u; i < 4u; ++i) {
            GLfloat value = values[i];

            unit->env_color[i] = value < 0.0f ? 0.0f
                               : (value > 1.0f ? 1.0f : value);
        }
        unit->env_color_packed =
            (v9x_gl_tex_byte(unit->env_color[0]) << 16) |
            (v9x_gl_tex_byte(unit->env_color[1]) << 8) |
            v9x_gl_tex_byte(unit->env_color[2]);
        unit->env_color_argb = unit->env_color_packed |
                               (v9x_gl_tex_byte(unit->env_color[3]) << 24);
        return;
    }
    v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
}

void v9x_gl_tex_save_units(V9X_GL_TEXTURES *textures,
                           V9X_GL_TEXUNIT_SAVED *units, v9x_u32 *active)
{
    unsigned int unit;

    for (unit = 0u; unit < V9X_GL_TEXTURE_UNITS; ++unit) {
        /* The bound name always has an object: binding makes one, and
         * deleting a bound one rebinds the default. */
        const V9X_GL_TEXOBJ *object =
            v9x_gl_texobj_find(textures, textures->units[unit].bound);

        units[unit].unit = textures->units[unit];
        units[unit].min_filter = object->min_filter;
        units[unit].mag_filter = object->mag_filter;
        units[unit].wrap_s = object->wrap_s;
        units[unit].wrap_t = object->wrap_t;
    }
    *active = textures->active;
}

int v9x_gl_tex_restore_units(V9X_GL_TEXTURES *textures,
                             const V9X_GL_TEXUNIT_SAVED *units,
                             v9x_u32 active)
{
    unsigned int unit;
    int made = 1;

    for (unit = 0u; unit < V9X_GL_TEXTURE_UNITS; ++unit) {
        GLuint name = units[unit].unit.bound;
        V9X_GL_TEXOBJ *object = v9x_gl_texobj_find(textures, name);

        textures->units[unit] = units[unit].unit;
        /* A cube deleted since the save reverts to the default cube: its
         * images went with it, and no parameters were saved for it. */
        if (v9x_gl_texobj_find_cube(textures,
                                    textures->units[unit].bound_cube) == 0) {
            textures->units[unit].bound_cube = 0u;
        }
        /* Deleted since the save: an object again, as binding the name
         * would make it. */
        if (object == 0) {
            object = v9x_gl_texobj_slot(textures);
            if (object == 0) {
                textures->units[unit].bound = 0u;
                made = 0;
                continue;
            }
            v9x_gl_texobj_defaults(object, name);
        }
        object->min_filter = units[unit].min_filter;
        object->mag_filter = units[unit].mag_filter;
        object->wrap_s = units[unit].wrap_s;
        object->wrap_t = units[unit].wrap_t;
    }
    textures->active = active;
    return made;
}

/* The texture parameter and environment names the queries answer. */
#define V9X_GL_TEXTURE_BORDER_COLOR 0x1004u
#define V9X_GL_TEXTURE_PRIORITY     0x8066u
#define V9X_GL_TEXTURE_RESIDENT     0x8067u
#define V9X_GL_TEXTURE_WIDTH        0x1000u
#define V9X_GL_TEXTURE_HEIGHT       0x1001u
#define V9X_GL_TEXTURE_INTERNAL_FORMAT 0x1003u
#define V9X_GL_TEXTURE_BORDER       0x1005u
#define V9X_GL_TEXTURE_RED_SIZE     0x805Cu
#define V9X_GL_TEXTURE_INTENSITY_SIZE 0x8061u

unsigned int v9x_gl_tex_get_parameter(V9X_GL_STATE *state,
                                      V9X_GL_TEXTURES *textures,
                                      GLenum target, GLenum pname,
                                      GLfloat *out, int *colour)
{
    const V9X_GL_TEXOBJ *object;
    unsigned int i;
    unsigned int face;

    if (!v9x_gl_tex_allowed(state)) {
        return 0u;
    }
    object = v9x_gl_tex_target(state, textures, target, 0, &face);
    if (object == 0) {
        return 0u;
    }
    *colour = 0;
    switch (pname) {
    case V9X_GL_TEXTURE_MIN_FILTER:
        out[0] = (GLfloat)object->min_filter;
        return 1u;
    case V9X_GL_TEXTURE_MAG_FILTER:
        out[0] = (GLfloat)object->mag_filter;
        return 1u;
    case V9X_GL_TEXTURE_WRAP_S:
        out[0] = (GLfloat)object->wrap_s;
        return 1u;
    case V9X_GL_TEXTURE_WRAP_T:
        out[0] = (GLfloat)object->wrap_t;
        return 1u;
    case V9X_GL_TEXTURE_MAX_LEVEL:
        out[0] = (GLfloat)object->max_level;
        return 1u;
    case V9X_GL_TEXTURE_BORDER_COLOR:
        /* Its initial value: glTexParameter accepts and keeps no border
         * colour, since borders are not drawn. */
        for (i = 0u; i < 4u; ++i) {
            out[i] = 0.0f;
        }
        *colour = 1;
        return 4u;
    case V9X_GL_TEXTURE_PRIORITY:
        /* Likewise the initial 1: priorities are accepted and not kept. */
        out[0] = 1.0f;
        return 1u;
    case V9X_GL_TEXTURE_RESIDENT:
        /* Every image is in the ICD's memory, which is where it is drawn
         * from or copied to the card from. */
        out[0] = 1.0f;
        return 1u;
    default:
        v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
        return 0u;
    }
}

/* A component's bits in a base format's storage (gl_texture.h), indexed
 * from RED_SIZE: red, green, blue, alpha, luminance, intensity. */
static GLfloat v9x_gl_tex_component_bits(GLenum base, unsigned int component)
{
    static const unsigned char rgb[6] = { 5, 6, 5, 0, 0, 0 };
    static const unsigned char rgba[6] = { 4, 4, 4, 4, 0, 0 };
    static const unsigned char alpha[6] = { 0, 0, 0, 4, 0, 0 };
    static const unsigned char luminance[6] = { 0, 0, 0, 0, 5, 0 };
    static const unsigned char luminance_alpha[6] = { 0, 0, 0, 4, 4, 0 };
    static const unsigned char intensity[6] = { 0, 0, 0, 0, 0, 4 };
    const unsigned char *bits;

    switch (base) {
    case V9X_GL_RGB: bits = rgb; break;
    case V9X_GL_RGBA: bits = rgba; break;
    case V9X_GL_ALPHA: bits = alpha; break;
    case V9X_GL_LUMINANCE: bits = luminance; break;
    case V9X_GL_LUMINANCE_ALPHA: bits = luminance_alpha; break;
    case V9X_GL_INTENSITY: bits = intensity; break;
    default: return 0.0f;
    }
    return (GLfloat)bits[component];
}

unsigned int v9x_gl_tex_get_level_parameter(V9X_GL_STATE *state,
                                            V9X_GL_TEXTURES *textures,
                                            GLenum target, GLint level,
                                            GLenum pname, GLfloat *out)
{
    V9X_GL_TEXOBJ *object = 0;
    const V9X_GL_TEXLEVEL *image;
    v9x_u32 width;
    v9x_u32 height;
    GLenum base;
    GLfloat absent_format;
    unsigned int face = 0u;
    int present;

    if (!v9x_gl_tex_allowed(state)) {
        return 0u;
    }
    if (target != V9X_GL_PROXY_TEXTURE_2D) {
        /* TEXTURE_2D or a cube face (ARB_texture_cube_map). */
        object = v9x_gl_tex_target(state, textures, target, 1, &face);
        if (object == 0) {
            return 0u;
        }
    }
    if (level < 0 || level >= (GLint)V9X_GL_TEXTURE_LEVELS) {
        v9x_gl_state_error(state, V9X_GL_INVALID_VALUE);
        return 0u;
    }
    if (object == 0) {
        /* A proxy that could not be made has all its state zero (3.8.1),
         * its internal format too. */
        width = textures->proxy[level].width;
        height = textures->proxy[level].height;
        base = textures->proxy[level].base_format;
        present = base != 0u;
        absent_format = 0.0f;
    } else {
        image = v9x_gl_texobj_level(object, face, (unsigned int)level);
        width = image != 0 ? image->width : 0ul;
        height = image != 0 ? image->height : 0ul;
        base = object->base_format;
        present = image != 0 && image->texels != 0 && base != 0u;
        absent_format = 1.0f;
    }
    if (pname >= V9X_GL_TEXTURE_RED_SIZE &&
        pname <= V9X_GL_TEXTURE_INTENSITY_SIZE) {
        out[0] = present
            ? v9x_gl_tex_component_bits(
                  base, (unsigned int)(pname - V9X_GL_TEXTURE_RED_SIZE))
            : 0.0f;
        return 1u;
    }
    switch (pname) {
    case V9X_GL_TEXTURE_WIDTH:
        out[0] = present ? (GLfloat)(long)width : 0.0f;
        return 1u;
    case V9X_GL_TEXTURE_HEIGHT:
        out[0] = present ? (GLfloat)(long)height : 0.0f;
        return 1u;
    case V9X_GL_TEXTURE_INTERNAL_FORMAT:
        out[0] = present ? (GLfloat)base : absent_format;
        return 1u;
    case V9X_GL_TEXTURE_BORDER:
        out[0] = 0.0f;
        return 1u;
    default:
        v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
        return 0u;
    }
}

unsigned int v9x_gl_tex_get_env(V9X_GL_STATE *state,
                                V9X_GL_TEXTURES *textures, GLenum target,
                                GLenum pname, GLfloat *out, int *colour)
{
    const V9X_GL_TEXUNIT *unit = &V9X_GL_TEX_SELECTED(textures);
    unsigned int i;

    if (!v9x_gl_tex_allowed(state)) {
        return 0u;
    }
    if (target != V9X_GL_TEXTURE_ENV) {
        v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
        return 0u;
    }
    *colour = 0;
    if (pname == V9X_GL_TEXTURE_ENV_MODE) {
        out[0] = (GLfloat)unit->env_mode;
        return 1u;
    }
    if (pname == V9X_GL_COMBINE_RGB_ARB) {
        out[0] = (GLfloat)unit->combine.rgb;
        return 1u;
    }
    if (pname == V9X_GL_COMBINE_ALPHA_ARB) {
        out[0] = (GLfloat)unit->combine.alpha;
        return 1u;
    }
    if (pname == V9X_GL_RGB_SCALE_ARB) {
        out[0] = unit->combine.rgb_scale;
        return 1u;
    }
    if (pname == V9X_GL_ALPHA_SCALE) {
        out[0] = unit->combine.alpha_scale;
        return 1u;
    }
    for (i = 0u; i < V9X_GL_COMBINE_ARGS; ++i) {
        if (pname == V9X_GL_SOURCE0_RGB_ARB + i) {
            out[0] = (GLfloat)unit->combine.source_rgb[i];
            return 1u;
        }
        if (pname == V9X_GL_SOURCE0_ALPHA_ARB + i) {
            out[0] = (GLfloat)unit->combine.source_alpha[i];
            return 1u;
        }
        if (pname == V9X_GL_OPERAND0_RGB_ARB + i) {
            out[0] = (GLfloat)unit->combine.operand_rgb[i];
            return 1u;
        }
        if (pname == V9X_GL_OPERAND0_ALPHA_ARB + i) {
            out[0] = (GLfloat)unit->combine.operand_alpha[i];
            return 1u;
        }
    }
    if (pname == V9X_GL_TEXTURE_ENV_COLOR) {
        for (i = 0u; i < 4u; ++i) {
            out[i] = unit->env_color[i];
        }
        *colour = 1;
        return 4u;
    }
    v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
    return 0u;
}

/* The unit `target` names counting from `first`, or INVALID_ENUM. */
static void gl_tex_select_from(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                               GLenum target, GLenum first)
{
    if (target < first || target >= first + V9X_GL_TEXTURE_UNITS) {
        v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
        return;
    }
    textures->active = (v9x_u32)(target - first);
    v9x_gl_matrices_texture_unit(&state->matrices,
                                 (unsigned int)textures->active);
}

void v9x_gl_tex_select(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                       GLenum target)
{
    gl_tex_select_from(state, textures, target, V9X_GL_TEXTURE0_SGIS);
}

void v9x_gl_tex_active(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                       GLenum target)
{
    gl_tex_select_from(state, textures, target, V9X_GL_TEXTURE0_ARB);
}

int v9x_gl_tex_enable_selected(V9X_GL_TEXTURES *textures, GLenum cap,
                               int enable)
{
    /* The cube enable is every unit's own, unit 0's included. */
    if (cap == V9X_GL_TEXTURE_CUBE_MAP_ARB) {
        V9X_GL_TEX_SELECTED(textures).cube_enabled = enable ? 1 : 0;
        return 1;
    }
    if (textures->active == 0ul) {
        return 0;
    }
    if (cap >= V9X_GL_TEXTURE_GEN_S_CAP && cap <= V9X_GL_TEXTURE_GEN_Q_CAP) {
        v9x_u32 bit = 1ul << (cap - V9X_GL_TEXTURE_GEN_S_CAP);

        if (enable) {
            V9X_GL_TEX_SELECTED(textures).gen_enabled |= bit;
        } else {
            V9X_GL_TEX_SELECTED(textures).gen_enabled &= ~bit;
        }
        return 1;
    }
    if (cap != V9X_GL_TEXTURE_2D) {
        return 0;
    }
    V9X_GL_TEX_SELECTED(textures).enabled = enable ? 1 : 0;
    return 1;
}

int v9x_gl_tex_is_enabled_selected(const V9X_GL_TEXTURES *textures,
                                   GLenum cap, GLboolean *enabled)
{
    if (cap == V9X_GL_TEXTURE_CUBE_MAP_ARB) {
        *enabled = V9X_GL_TEX_SELECTED(textures).cube_enabled ? 1 : 0;
        return 1;
    }
    if (textures->active == 0ul) {
        return 0;
    }
    if (cap >= V9X_GL_TEXTURE_GEN_S_CAP && cap <= V9X_GL_TEXTURE_GEN_Q_CAP) {
        *enabled = (V9X_GL_TEX_SELECTED(textures).gen_enabled &
                    (1ul << (cap - V9X_GL_TEXTURE_GEN_S_CAP))) != 0ul ? 1
                                                                       : 0;
        return 1;
    }
    if (cap != V9X_GL_TEXTURE_2D) {
        return 0;
    }
    *enabled = V9X_GL_TEX_SELECTED(textures).enabled ? 1 : 0;
    return 1;
}

void v9x_gl_pixel_store(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                        GLenum pname, GLint value)
{
    if (!v9x_gl_tex_allowed(state)) {
        return;
    }
    switch (pname) {
    case V9X_GL_UNPACK_ALIGNMENT:
    case 0x0D05u:               /* PACK_ALIGNMENT */
        if (value != 1 && value != 2 && value != 4 && value != 8) {
            v9x_gl_state_error(state, V9X_GL_INVALID_VALUE);
            return;
        }
        if (pname == V9X_GL_UNPACK_ALIGNMENT) {
            textures->unpack_alignment = value;
        } else {
            textures->pack[5] = value;
        }
        return;
    case 0x0CF2u:               /* UNPACK_ROW_LENGTH */
    case 0x0CF3u:               /* UNPACK_SKIP_ROWS */
    case 0x0CF4u:               /* UNPACK_SKIP_PIXELS */
    case 0x0D02u:               /* PACK_ROW_LENGTH */
    case 0x0D03u:               /* PACK_SKIP_ROWS */
    case 0x0D04u:               /* PACK_SKIP_PIXELS */
        if (value < 0) {
            v9x_gl_state_error(state, V9X_GL_INVALID_VALUE);
            return;
        }
        if (pname == 0x0CF2u) {
            textures->unpack_row_length = value;
        } else if (pname == 0x0CF3u) {
            textures->unpack_skip_rows = value;
        } else if (pname == 0x0CF4u) {
            textures->unpack_skip_pixels = value;
        } else {
            textures->pack[pname - 0x0D00u] = value;
        }
        return;
    case 0x0CF0u:               /* UNPACK_SWAP_BYTES */
        textures->unpack_swap_bytes = value != 0 ? 1 : 0;
        return;
    case 0x0CF1u:               /* UNPACK_LSB_FIRST: bitmaps only */
    case 0x0D00u:
    case 0x0D01u:
        return;
    default:
        v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
        return;
    }
}

/* The base internal format an internalformat names, or zero (3.8.1, table
 * 3.15 and 3.16: 1..4 and the base and sized symbolic formats). */
static GLenum v9x_gl_tex_base_format(GLint internal_format)
{
    GLint f = internal_format;

    if (f == 1 || f == (GLint)V9X_GL_LUMINANCE ||
        (f >= 0x803F && f <= 0x8042)) {
        return V9X_GL_LUMINANCE;
    }
    if (f == 2 || f == (GLint)V9X_GL_LUMINANCE_ALPHA ||
        (f >= 0x8043 && f <= 0x8048)) {
        return V9X_GL_LUMINANCE_ALPHA;
    }
    if (f == 3 || f == (GLint)V9X_GL_RGB || f == 0x2A10 ||
        (f >= 0x804F && f <= 0x8054)) {
        return V9X_GL_RGB;
    }
    if (f == 4 || f == (GLint)V9X_GL_RGBA || (f >= 0x8055 && f <= 0x805B)) {
        return V9X_GL_RGBA;
    }
    if (f == (GLint)V9X_GL_ALPHA || (f >= 0x803B && f <= 0x803E)) {
        return V9X_GL_ALPHA;
    }
    if (f == (GLint)V9X_GL_INTENSITY || (f >= 0x804A && f <= 0x804D)) {
        return V9X_GL_INTENSITY;
    }
    return 0u;
}

/* GL 1.2's (and EXT_bgra's) formats: RGB and RGBA with blue first. */
#define V9X_GL_BGR  0x80E0u
#define V9X_GL_BGRA 0x80E1u

/* Components per pixel of a transfer format, or zero. */
static unsigned int v9x_gl_tex_components(GLenum format)
{
    switch (format) {
    case V9X_GL_ALPHA:
    case V9X_GL_LUMINANCE:
    case 0x1903u:           /* RED */
    case 0x1904u:           /* GREEN */
    case 0x1905u:           /* BLUE */
        return 1u;
    case V9X_GL_LUMINANCE_ALPHA:
        return 2u;
    case V9X_GL_RGB:
    case V9X_GL_BGR:
        return 3u;
    case V9X_GL_RGBA:
    case V9X_GL_BGRA:
        return 4u;
    default:
        return 0u;
    }
}

static int v9x_gl_tex_power_of_two(GLsizei value)
{
    return value > 0 && (value & (value - 1)) == 0 &&
           value <= (GLsizei)V9X_GL_TEXTURE_SIZE_MAX;
}

/* A byte as an n-bit field, rounded (c * (2^n - 1) + 127) / 255. */
static v9x_u32 v9x_gl_tex_field(v9x_u32 value, v9x_u32 bits)
{
    v9x_u32 maximum = (1ul << bits) - 1ul;

    return (value * maximum + 127ul) / 255ul;
}

/*
 * One source pixel as the object's 16-bit texel: first to R, G, B, A as
 * 3.6.4's conversion to RGBA does (L to R=G=B, a missing alpha to 1, a
 * missing colour to 0), then to the base internal format's components
 * (table 3.15), then packed into the storage layout.
 */
static v9x_u16 v9x_gl_tex_texel(const v9x_u8 *source, GLenum format,
                                GLenum base)
{
    v9x_u32 r = 0ul;
    v9x_u32 g = 0ul;
    v9x_u32 b = 0ul;
    v9x_u32 a = 255ul;
    v9x_u32 l;

    switch (format) {
    case V9X_GL_ALPHA:
        a = source[0];
        break;
    case V9X_GL_LUMINANCE:
        r = g = b = source[0];
        break;
    case V9X_GL_LUMINANCE_ALPHA:
        r = g = b = source[0];
        a = source[1];
        break;
    case 0x1903u:
        r = source[0];
        break;
    case 0x1904u:
        g = source[0];
        break;
    case 0x1905u:
        b = source[0];
        break;
    case V9X_GL_RGB:
        r = source[0];
        g = source[1];
        b = source[2];
        break;
    case V9X_GL_BGR:
        b = source[0];
        g = source[1];
        r = source[2];
        break;
    case V9X_GL_BGRA:
        b = source[0];
        g = source[1];
        r = source[2];
        a = source[3];
        break;
    default:
        r = source[0];
        g = source[1];
        b = source[2];
        a = source[3];
        break;
    }
    l = r;      /* LUMINANCE and INTENSITY take R (table 3.15) */
    switch (base) {
    case V9X_GL_RGB:
        return (v9x_u16)((v9x_gl_tex_field(r, 5ul) << 11) |
                         (v9x_gl_tex_field(g, 6ul) << 5) |
                         v9x_gl_tex_field(b, 5ul));
    case V9X_GL_LUMINANCE:
        return (v9x_u16)((v9x_gl_tex_field(l, 5ul) << 11) |
                         (v9x_gl_tex_field(l, 6ul) << 5) |
                         v9x_gl_tex_field(l, 5ul));
    case V9X_GL_ALPHA:
        /* White colour: the environment's colour-from-fragment cases use
         * MODULATE, and a white texel makes that the fragment's colour. */
        return (v9x_u16)((v9x_gl_tex_field(a, 4ul) << 12) | 0x0FFFul);
    case V9X_GL_LUMINANCE_ALPHA:
        return (v9x_u16)((v9x_gl_tex_field(a, 4ul) << 12) |
                         (v9x_gl_tex_field(l, 4ul) * 0x111ul));
    case V9X_GL_INTENSITY:
        return (v9x_u16)((v9x_gl_tex_field(l, 4ul) << 12) |
                         (v9x_gl_tex_field(l, 4ul) * 0x111ul));
    default:                /* RGBA */
        return (v9x_u16)((v9x_gl_tex_field(a, 4ul) << 12) |
                         (v9x_gl_tex_field(r, 4ul) << 8) |
                         (v9x_gl_tex_field(g, 4ul) << 4) |
                         v9x_gl_tex_field(b, 4ul));
    }
}

/* The source byte offset of pixel (x, y) under the unpack parameters
 * (3.6.3: row length, skips, alignment). `pixel_bytes` is the components
 * times the type's size. Rounding the row in bytes is the spec's rule for
 * a component smaller than the alignment, and is exact otherwise, since
 * every legal alignment is then 1 or a multiple of the component. */
static v9x_u32 v9x_gl_tex_source_offset(const V9X_GL_TEXTURES *textures,
                                        GLsizei width, unsigned int pixel_bytes,
                                        GLsizei x, GLsizei y)
{
    v9x_u32 row_pixels = textures->unpack_row_length > 0
        ? (v9x_u32)textures->unpack_row_length : (v9x_u32)width;
    v9x_u32 alignment = (v9x_u32)textures->unpack_alignment;
    v9x_u32 row_bytes = row_pixels * pixel_bytes;

    row_bytes = (row_bytes + alignment - 1ul) / alignment * alignment;
    return ((v9x_u32)textures->unpack_skip_rows + (v9x_u32)y) * row_bytes +
           ((v9x_u32)textures->unpack_skip_pixels + (v9x_u32)x) *
               pixel_bytes;
}

/* GL_EXT_packed_pixels' types: one element per pixel, its fields the
 * format's components from the most significant bits down. */
#define V9X_GL_UNSIGNED_BYTE_3_3_2        0x8032u
#define V9X_GL_UNSIGNED_SHORT_4_4_4_4     0x8033u
#define V9X_GL_UNSIGNED_SHORT_5_5_5_1     0x8034u
#define V9X_GL_UNSIGNED_INT_8_8_8_8       0x8035u
#define V9X_GL_UNSIGNED_INT_10_10_10_2    0x8036u
/* GL 1.2's (3.6.4, table 3.8): 5_6_5 the same way, and the reversed types,
 * whose fields run from the least significant bits up. */
#define V9X_GL_UNSIGNED_BYTE_2_3_3_REV    0x8362u
#define V9X_GL_UNSIGNED_SHORT_5_6_5       0x8363u
#define V9X_GL_UNSIGNED_SHORT_5_6_5_REV   0x8364u
#define V9X_GL_UNSIGNED_SHORT_4_4_4_4_REV 0x8365u
#define V9X_GL_UNSIGNED_SHORT_1_5_5_5_REV 0x8366u
#define V9X_GL_UNSIGNED_INT_8_8_8_8_REV   0x8367u
#define V9X_GL_UNSIGNED_INT_2_10_10_10_REV 0x8368u

/* A packed type's element size in bytes, its field widths in bits in
 * component order (the format's first component first), how many there
 * are (the components its format must have), and whether the first field
 * is in the least significant bits (the _REV types) or the most. */
typedef struct v9x_gl_tex_packing {
    GLenum type;
    unsigned int size;
    unsigned int fields;
    unsigned char width[4];
    int reversed;
} V9X_GL_TEX_PACKING;

static const V9X_GL_TEX_PACKING v9x_gl_tex_packings[] = {
    { V9X_GL_UNSIGNED_BYTE_3_3_2, 1u, 3u, { 3u, 3u, 2u, 0u }, 0 },
    { V9X_GL_UNSIGNED_SHORT_4_4_4_4, 2u, 4u, { 4u, 4u, 4u, 4u }, 0 },
    { V9X_GL_UNSIGNED_SHORT_5_5_5_1, 2u, 4u, { 5u, 5u, 5u, 1u }, 0 },
    { V9X_GL_UNSIGNED_INT_8_8_8_8, 4u, 4u, { 8u, 8u, 8u, 8u }, 0 },
    { V9X_GL_UNSIGNED_INT_10_10_10_2, 4u, 4u, { 10u, 10u, 10u, 2u }, 0 },
    { V9X_GL_UNSIGNED_BYTE_2_3_3_REV, 1u, 3u, { 3u, 3u, 2u, 0u }, 1 },
    { V9X_GL_UNSIGNED_SHORT_5_6_5, 2u, 3u, { 5u, 6u, 5u, 0u }, 0 },
    { V9X_GL_UNSIGNED_SHORT_5_6_5_REV, 2u, 3u, { 5u, 6u, 5u, 0u }, 1 },
    { V9X_GL_UNSIGNED_SHORT_4_4_4_4_REV, 2u, 4u, { 4u, 4u, 4u, 4u }, 1 },
    { V9X_GL_UNSIGNED_SHORT_1_5_5_5_REV, 2u, 4u, { 5u, 5u, 5u, 1u }, 1 },
    { V9X_GL_UNSIGNED_INT_8_8_8_8_REV, 4u, 4u, { 8u, 8u, 8u, 8u }, 1 },
    { V9X_GL_UNSIGNED_INT_2_10_10_10_REV, 4u, 4u, { 10u, 10u, 10u, 2u }, 1 }
};

/* The packing of a packed type, or null for one that is not packed. */
static const V9X_GL_TEX_PACKING *v9x_gl_tex_packing(GLenum type)
{
    unsigned int i;

    for (i = 0u; i < sizeof(v9x_gl_tex_packings) /
                         sizeof(v9x_gl_tex_packings[0]); ++i) {
        if (v9x_gl_tex_packings[i].type == type) {
            return &v9x_gl_tex_packings[i];
        }
    }
    return 0;
}

/* Bytes in one pixel of `components` components in a transfer type the
 * uploads convert: a packed type's element holds the whole pixel. */
static unsigned int v9x_gl_tex_pixel_bytes(GLenum type,
                                           unsigned int components)
{
    const V9X_GL_TEX_PACKING *packing = v9x_gl_tex_packing(type);

    if (packing != 0) {
        return packing->size;
    }
    return components * (type == V9X_GL_UNSIGNED_SHORT ? 2u : 1u);
}

/*
 * One packed element's fields as bytes, in component order. The element is
 * read in memory order, swapped when UNPACK_SWAP_BYTES says so; its first
 * field is in the most significant bits, or the least for a _REV type. A
 * field f of n bits stands for f / (2^n - 1) (EXT_packed_pixels), rounded
 * here to the nearest byte step.
 */
static void v9x_gl_tex_fetch_packed(const V9X_GL_TEXTURES *textures,
                                    const v9x_u8 *source,
                                    const V9X_GL_TEX_PACKING *packing,
                                    v9x_u8 *bytes)
{
    unsigned int size = packing->size;
    v9x_u32 element = 0ul;
    unsigned int shift = packing->reversed ? 0u : size * 8u;
    unsigned int i;

    /* Little endian in memory, as every x86 GL reads a native element. */
    for (i = 0u; i < size; ++i) {
        unsigned int at = textures->unpack_swap_bytes ? i : size - 1u - i;

        element = (element << 8) | source[at];
    }
    for (i = 0u; i < packing->fields; ++i) {
        v9x_u32 maximum = (1ul << packing->width[i]) - 1ul;
        v9x_u32 value;

        if (packing->reversed) {
            value = (element >> shift) & maximum;
            shift += packing->width[i];
        } else {
            shift -= packing->width[i];
            value = (element >> shift) & maximum;
        }
        bytes[i] = (v9x_u8)((value * 255ul + maximum / 2ul) / maximum);
    }
}

/*
 * One source pixel's components as bytes, the form v9x_gl_tex_texel
 * takes. An UNSIGNED_SHORT component c stands for c / 65535 (3.6.4,
 * table 2.6), rounded here to the nearest of the 256 byte steps; little
 * endian in memory unless UNPACK_SWAP_BYTES says otherwise.
 */
static void v9x_gl_tex_fetch(const V9X_GL_TEXTURES *textures,
                             const v9x_u8 *source, GLenum type,
                             unsigned int components, v9x_u8 *bytes)
{
    const V9X_GL_TEX_PACKING *packing = v9x_gl_tex_packing(type);
    unsigned int i;
    v9x_u32 value;

    if (packing != 0) {
        v9x_gl_tex_fetch_packed(textures, source, packing, bytes);
        return;
    }
    for (i = 0u; i < components; ++i) {
        if (type != V9X_GL_UNSIGNED_SHORT) {
            bytes[i] = source[i];
            continue;
        }
        value = textures->unpack_swap_bytes
            ? ((v9x_u32)source[2u * i] << 8) | source[2u * i + 1u]
            : ((v9x_u32)source[2u * i + 1u] << 8) | source[2u * i];
        bytes[i] = (v9x_u8)((value * 255ul + 32767ul) / 65535ul);
    }
}

/*
 * A row of the common layouts, 8-bit RGB, BGR, RGBA or BGRA into an RGB or
 * RGBA texture, by table: the fields v9x_gl_tex_texel computes, already in
 * place. A video player replaces its whole texture every frame, and through
 * the general path below 720p cost 39 ms a frame on an i5-4570, which left
 * VLC at 20 frames a second (docs\issues\2026-12-16-vlc-large-video-
 * textures.md). Zero for any other layout, which the caller converts pixel
 * by pixel.
 */
static v9x_u16 v9x_gl_tex_row_565[3][256];
static v9x_u16 v9x_gl_tex_row_4444[4][256];
static int v9x_gl_tex_row_ready;

static void v9x_gl_tex_row_tables(void)
{
    v9x_u32 i;

    for (i = 0ul; i < 256ul; ++i) {
        v9x_gl_tex_row_565[0][i] = (v9x_u16)(v9x_gl_tex_field(i, 5ul) << 11);
        v9x_gl_tex_row_565[1][i] = (v9x_u16)(v9x_gl_tex_field(i, 6ul) << 5);
        v9x_gl_tex_row_565[2][i] = (v9x_u16)v9x_gl_tex_field(i, 5ul);
        v9x_gl_tex_row_4444[0][i] = (v9x_u16)(v9x_gl_tex_field(i, 4ul) << 8);
        v9x_gl_tex_row_4444[1][i] = (v9x_u16)(v9x_gl_tex_field(i, 4ul) << 4);
        v9x_gl_tex_row_4444[2][i] = (v9x_u16)v9x_gl_tex_field(i, 4ul);
        v9x_gl_tex_row_4444[3][i] = (v9x_u16)(v9x_gl_tex_field(i, 4ul) << 12);
    }
    /* Set last: every writer stores the same values, so two threads here
     * at once do no harm. */
    v9x_gl_tex_row_ready = 1;
}

static int v9x_gl_tex_row(const v9x_u8 *source, v9x_u16 *out, v9x_u32 width,
                          GLenum format, GLenum type, GLenum base)
{
    unsigned int step;
    unsigned int red;
    unsigned int blue;
    v9x_u32 x;

    if (type != V9X_GL_UNSIGNED_BYTE ||
        (base != V9X_GL_RGB && base != V9X_GL_RGBA)) {
        return 0;
    }
    switch (format) {
    case V9X_GL_RGB:  step = 3u; red = 0u; break;
    case V9X_GL_BGR:  step = 3u; red = 2u; break;
    case V9X_GL_RGBA: step = 4u; red = 0u; break;
    case V9X_GL_BGRA: step = 4u; red = 2u; break;
    default:          return 0;
    }
    blue = 2u - red;
    if (!v9x_gl_tex_row_ready) {
        v9x_gl_tex_row_tables();
    }
    if (base == V9X_GL_RGB) {
        for (x = 0ul; x < width; ++x) {
            out[x] = (v9x_u16)(v9x_gl_tex_row_565[0][source[red]] |
                               v9x_gl_tex_row_565[1][source[1]] |
                               v9x_gl_tex_row_565[2][source[blue]]);
            source += step;
        }
    } else if (step == 4u) {
        for (x = 0ul; x < width; ++x) {
            out[x] = (v9x_u16)(v9x_gl_tex_row_4444[0][source[red]] |
                               v9x_gl_tex_row_4444[1][source[1]] |
                               v9x_gl_tex_row_4444[2][source[blue]] |
                               v9x_gl_tex_row_4444[3][source[3]]);
            source += 4;
        }
    } else {
        /* No alpha in the source reads as 1. */
        for (x = 0ul; x < width; ++x) {
            out[x] = (v9x_u16)(v9x_gl_tex_row_4444[0][source[red]] |
                               v9x_gl_tex_row_4444[1][source[1]] |
                               v9x_gl_tex_row_4444[2][source[blue]] |
                               0xF000u);
            source += 3;
        }
    }
    return 1;
}

/*
 * A client image of width by height, under the unpack parameters, as the
 * texture's texels: out is the first row's first texel and stride a row's
 * length in texels.
 */
static void v9x_gl_tex_convert(const V9X_GL_TEXTURES *textures,
                               const void *pixels, GLsizei width,
                               GLsizei height, GLenum format, GLenum type,
                               GLenum base, v9x_u16 *out, v9x_u32 stride)
{
    unsigned int components = v9x_gl_tex_components(format);
    unsigned int pixel_bytes = v9x_gl_tex_pixel_bytes(type, components);
    v9x_u8 bytes[4];
    GLsizei x;
    GLsizei y;

    for (y = 0; y < height; ++y) {
        const v9x_u8 *source =
            (const v9x_u8 *)pixels +
            v9x_gl_tex_source_offset(textures, width, pixel_bytes, 0, y);

        if (!v9x_gl_tex_row(source, out, (v9x_u32)width, format, type,
                            base)) {
            for (x = 0; x < width; ++x) {
                v9x_gl_tex_fetch(textures, source, type, components, bytes);
                out[x] = v9x_gl_tex_texel(bytes, format, base);
                source += pixel_bytes;
            }
        }
        out += stride;
    }
}

/* The target, format and type checks glTexImage2D and glTexSubImage2D
 * share; only glTexImage2D takes the proxy (`proxy_allowed`), as there is
 * no image of a proxy to replace part of (3.8.2). */
static int v9x_gl_tex_format_checks(V9X_GL_STATE *state, GLenum target,
                                    GLenum format, GLenum type,
                                    int proxy_allowed)
{
    const V9X_GL_TEX_PACKING *packing = v9x_gl_tex_packing(type);
    /* TEXTURE_2D, a cube face (ARB_texture_cube_map), or the proxy. */
    int target_ok = target == V9X_GL_TEXTURE_2D ||
                    (target >= V9X_GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB &&
                     target <= V9X_GL_TEXTURE_CUBE_MAP_NEGATIVE_Z_ARB) ||
                    (proxy_allowed && target == V9X_GL_PROXY_TEXTURE_2D);

    if (!target_ok || v9x_gl_tex_components(format) == 0u) {
        v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
        return 0;
    }
    /* A packed type's fields are the format's components, so the counts
     * must agree: INVALID_OPERATION otherwise (EXT_packed_pixels). */
    if (packing != 0) {
        if (packing->fields != v9x_gl_tex_components(format)) {
            v9x_gl_state_error(state, V9X_GL_INVALID_OPERATION);
            return 0;
        }
        return 1;
    }
    /* UNSIGNED_BYTE, and UNSIGNED_SHORT for Windows 98's GLU32.DLL, whose
     * gluBuild2DMipmaps uploads every level in it. The other transfer
     * types (3.6.4) are legal and not yet converted, and are refused
     * rather than read wrongly. */
    if (type != V9X_GL_UNSIGNED_BYTE && type != V9X_GL_UNSIGNED_SHORT) {
        v9x_gl_state_error(state, V9X_GL_INVALID_ENUM);
        return 0;
    }
    return 1;
}

void v9x_gl_tex_image_2d(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                         GLenum target, GLint level, GLint internal_format,
                         GLsizei width, GLsizei height, GLint border,
                         GLenum format, GLenum type, const void *pixels)
{
    V9X_GL_TEXOBJ *object;
    V9X_GL_TEXLEVEL *slot;
    GLenum base;
    v9x_u16 *texels;
    unsigned int face;

    if (!v9x_gl_tex_allowed(state) ||
        !v9x_gl_tex_format_checks(state, target, format, type, 1)) {
        return;
    }
    base = v9x_gl_tex_base_format(internal_format);
    if (target == V9X_GL_PROXY_TEXTURE_2D) {
        V9X_GL_TEXPROXY *proxy;

        /* Arguments no image could have are errors for the proxy too; one
         * this card cannot hold (a border, an edge past its largest)
         * zeroes the proxy's level with no error (3.8.1). */
        if (base == 0u || level < 0 ||
            level >= (GLint)V9X_GL_TEXTURE_LEVELS || border < 0 ||
            border > 1 || width < 0 || height < 0 ||
            ((width - 2 * border) & (width - 2 * border - 1)) != 0 ||
            ((height - 2 * border) & (height - 2 * border - 1)) != 0) {
            v9x_gl_state_error(state, V9X_GL_INVALID_VALUE);
            return;
        }
        proxy = &textures->proxy[level];
        if (border != 0 || !v9x_gl_tex_power_of_two(width) ||
            !v9x_gl_tex_power_of_two(height) ||
            (v9x_u32)width > textures->size_max ||
            (v9x_u32)height > textures->size_max) {
            proxy->width = 0ul;
            proxy->height = 0ul;
            proxy->base_format = 0u;
            return;
        }
        proxy->width = (v9x_u32)width;
        proxy->height = (v9x_u32)height;
        proxy->base_format = base;
        return;
    }
    /* Borders (border 1) are legal in GL 1.1 and not implemented; refused
     * as a value the implementation cannot take. A cube face is square
     * (ARB_texture_cube_map). */
    if (base == 0u || level < 0 || level >= (GLint)V9X_GL_TEXTURE_LEVELS ||
        border != 0 || !v9x_gl_tex_power_of_two(width) ||
        !v9x_gl_tex_power_of_two(height) ||
        (target != V9X_GL_TEXTURE_2D && width != height)) {
        v9x_gl_state_error(state, V9X_GL_INVALID_VALUE);
        return;
    }
    object = v9x_gl_tex_target(state, textures, target, 1, &face);
    if (object == 0) {
        return;
    }
    /* The default cube gets its face storage at its first image. */
    if (target != V9X_GL_TEXTURE_2D &&
        !v9x_gl_texobj_cube_storage(textures, object)) {
        v9x_gl_state_error(state, V9X_GL_OUT_OF_MEMORY);
        return;
    }
    texels = (v9x_u16 *)textures->alloc((v9x_u32)width * (v9x_u32)height *
                                        2ul);
    if (texels == 0) {
        v9x_gl_state_error(state, V9X_GL_OUT_OF_MEMORY);
        return;
    }
    if (pixels != 0) {
        v9x_gl_tex_convert(textures, pixels, width, height, format, type, base,
                           texels, (v9x_u32)width);
    } else {
        v9x_u32 count = (v9x_u32)width * (v9x_u32)height;
        v9x_u32 i;

        for (i = 0ul; i < count; ++i) {
            texels[i] = 0u;
        }
    }
    slot = v9x_gl_texobj_level(object, face, (unsigned int)level);
    if (slot->texels != 0) {
        textures->release(slot->texels);
    }
    slot->texels = texels;
    slot->width = (v9x_u32)width;
    slot->height = (v9x_u32)height;
    ++object->revision;
    /* A new image: a copy from before it cannot be patched up. */
    v9x_gl_tex_dirty_reset(object);
    if (level == 0) {
        object->base_format = base;
        object->storage_format =
            base == V9X_GL_RGB || base == V9X_GL_LUMINANCE
                ? V9X_R3D_ABI_FORMAT_RGB565 : V9X_R3D_ABI_FORMAT_ARGB4444;
    }
}

void v9x_gl_tex_sub_image_2d(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                             GLenum target, GLint level, GLint xoffset,
                             GLint yoffset, GLsizei width, GLsizei height,
                             GLenum format, GLenum type, const void *pixels)
{
    V9X_GL_TEXOBJ *object;
    V9X_GL_TEXLEVEL *slot;
    unsigned int face;

    if (!v9x_gl_tex_allowed(state) ||
        !v9x_gl_tex_format_checks(state, target, format, type, 0)) {
        return;
    }
    if (level < 0 || level >= (GLint)V9X_GL_TEXTURE_LEVELS) {
        v9x_gl_state_error(state, V9X_GL_INVALID_VALUE);
        return;
    }
    object = v9x_gl_tex_target(state, textures, target, 1, &face);
    if (object == 0) {
        return;
    }
    slot = v9x_gl_texobj_level(object, face, (unsigned int)level);
    if (slot == 0 || slot->texels == 0) {
        v9x_gl_state_error(state, V9X_GL_INVALID_OPERATION);
        return;
    }
    if (xoffset < 0 || yoffset < 0 || width < 0 || height < 0 ||
        (v9x_u32)xoffset + (v9x_u32)width > slot->width ||
        (v9x_u32)yoffset + (v9x_u32)height > slot->height) {
        v9x_gl_state_error(state, V9X_GL_INVALID_VALUE);
        return;
    }
    v9x_gl_tex_convert(textures, pixels, width, height, format, type,
                       object->base_format,
                       slot->texels + (v9x_u32)yoffset * slot->width +
                           (v9x_u32)xoffset,
                       slot->width);
    /* The rectangles describe `levels` only, the one face a hardware copy
     * is made from today. */
    if (width != 0 && height != 0 && face == 0u) {
        V9X_GL_TEXRECT *dirty = &object->dirty[level];
        v9x_u32 right = (v9x_u32)xoffset + (v9x_u32)width;
        v9x_u32 bottom = (v9x_u32)yoffset + (v9x_u32)height;

        if (dirty->right <= dirty->left) {
            dirty->left = (v9x_u32)xoffset;
            dirty->top = (v9x_u32)yoffset;
            dirty->right = right;
            dirty->bottom = bottom;
        } else {
            if ((v9x_u32)xoffset < dirty->left) {
                dirty->left = (v9x_u32)xoffset;
            }
            if ((v9x_u32)yoffset < dirty->top) {
                dirty->top = (v9x_u32)yoffset;
            }
            if (right > dirty->right) {
                dirty->right = right;
            }
            if (bottom > dirty->bottom) {
                dirty->bottom = bottom;
            }
        }
    }
    ++object->revision;
}

static int v9x_gl_tex_uses_mipmaps(GLenum min_filter)
{
    return min_filter >= V9X_GL_NEAREST_MIPMAP_NEAREST &&
           min_filter <= V9X_GL_LINEAR_MIPMAP_LINEAR;
}

/* How many levels the object samples when complete, or zero when it is
 * not (3.8.9): level 0 present, and with a mipmap filter every level down
 * to 1x1, each extent max(1, half the one before), or down to
 * TEXTURE_MAX_LEVEL where that comes first (1.2, 3.8.10). */
static v9x_u32 v9x_gl_tex_complete(const V9X_GL_TEXOBJ *object)
{
    v9x_u32 width = object->levels[0].width;
    v9x_u32 height = object->levels[0].height;
    v9x_u32 level;

    if (object->levels[0].texels == 0) {
        return 0ul;
    }
    if (!v9x_gl_tex_uses_mipmaps(object->min_filter)) {
        return 1ul;
    }
    for (level = 1ul; (width > 1ul || height > 1ul) &&
                      level <= object->max_level;
         ++level) {
        width = width > 1ul ? width / 2ul : 1ul;
        height = height > 1ul ? height / 2ul : 1ul;
        if (level >= V9X_GL_TEXTURE_LEVELS ||
            object->levels[level].texels == 0 ||
            object->levels[level].width != width ||
            object->levels[level].height != height) {
            return 0ul;
        }
    }
    return level;
}

/* A 0..1 value as a byte, rounded, without a float-to-integer cast: the
 * nearest of the 256 steps by comparison. */
static v9x_u32 v9x_gl_tex_byte(GLfloat value)
{
    v9x_u32 low = 0ul;
    v9x_u32 high = 255ul;

    while (low < high) {
        v9x_u32 mid = (low + high + 1ul) / 2ul;

        if ((GLfloat)mid - 0.5f <= value * 255.0f) {
            low = mid;
        } else {
            high = mid - 1ul;
        }
    }
    return low;
}

void v9x_gl_tex_describe(const V9X_GL_STATE *state,
                         V9X_GL_TEXTURES *textures,
                         V9X_R3D_ABI_TEXTURE *out,
                         V9X_R3D_ABI_LEVEL *levels)
{
    v9x_gl_tex_describe_unit(state, textures, 0ul, out, levels);
}

void v9x_gl_tex_describe_unit(const V9X_GL_STATE *state,
                              V9X_GL_TEXTURES *textures, v9x_u32 unit,
                              V9X_R3D_ABI_TEXTURE *out,
                              V9X_R3D_ABI_LEVEL *levels)
{
    const V9X_GL_TEXUNIT *source;
    const V9X_GL_TEXOBJ *object;
    GLenum base;
    GLenum mode;
    int has_alpha;
    v9x_u32 count;
    v9x_u32 level;

    v9x_gl_tex_zero(out, sizeof(*out));
    out->storage = V9X_R3D_ABI_TEXTURE_NONE;
    if (unit >= V9X_GL_TEXTURE_UNITS) {
        return;
    }
    source = &textures->units[unit];
    mode = source->env_mode;
    if (unit == 0ul ? !v9x_gl_state_cap(state, V9X_GL_TEXTURE_2D)
                    : !source->enabled) {
        return;
    }
    object = v9x_gl_texobj_find(textures, source->bound);
    count = object != 0 ? v9x_gl_tex_complete(object) : 0ul;
    if (count == 0ul) {
        return;
    }
    for (level = 0ul; level < count; ++level) {
        const V9X_GL_TEXLEVEL *source = &object->levels[level];

        levels[level].pixels = source->texels;
        levels[level].width = source->width;
        levels[level].height = source->height;
        levels[level].pitch = source->width * 2ul;
        levels[level].bytes = source->width * source->height * 2ul;
    }
    out->storage = V9X_R3D_ABI_TEXTURE_CPU;
    out->format = object->storage_format;
    out->levels = levels;
    out->level_count = count;
    out->mag_filter = object->mag_filter == V9X_GL_LINEAR
        ? V9X_R3D_ABI_FILTER_LINEAR : V9X_R3D_ABI_FILTER_NEAREST;
    out->min_filter = (object->min_filter == V9X_GL_LINEAR ||
                       object->min_filter == V9X_GL_LINEAR_MIPMAP_NEAREST ||
                       object->min_filter == V9X_GL_LINEAR_MIPMAP_LINEAR)
        ? V9X_R3D_ABI_FILTER_LINEAR : V9X_R3D_ABI_FILTER_NEAREST;
    if (!v9x_gl_tex_uses_mipmaps(object->min_filter)) {
        out->mip = V9X_R3D_ABI_MIP_NONE;
    } else if (object->min_filter == V9X_GL_NEAREST_MIPMAP_NEAREST ||
               object->min_filter == V9X_GL_LINEAR_MIPMAP_NEAREST) {
        out->mip = V9X_R3D_ABI_MIP_POINT;
    } else {
        out->mip = V9X_R3D_ABI_MIP_LINEAR;
    }
    /* The rasterizer has one address mode for both axes; CLAMP on S
     * decides it. Different modes per axis are not drawn exactly yet. */
    out->address = object->wrap_s == V9X_GL_CLAMP
        ? V9X_R3D_ABI_ADDRESS_CLAMP : V9X_R3D_ABI_ADDRESS_WRAP;
    out->env_color = source->env_color_packed;

    /* Table 3.18, per base format, as the interface's colour and alpha ops.
     * ALPHA textures are stored white, so colour-from-the-fragment is
     * MODULATE for them. */
    base = object->base_format;
    has_alpha = base != V9X_GL_RGB && base != V9X_GL_LUMINANCE;
    if (mode == V9X_GL_REPLACE) {
        out->color_op = base == V9X_GL_ALPHA ? V9X_R3D_ABI_COLOROP_MODULATE
                                             : V9X_R3D_ABI_COLOROP_REPLACE;
        out->alpha_op = has_alpha ? V9X_R3D_ABI_ALPHAOP_REPLACE
                                  : V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    } else if (mode == V9X_GL_DECAL) {
        /* Undefined for ALPHA, LUMINANCE_ALPHA and INTENSITY (3.8.9); the
         * alpha-bearing ones take the RGBA equation. */
        out->color_op = has_alpha ? V9X_R3D_ABI_COLOROP_DECALALPHA
                                  : V9X_R3D_ABI_COLOROP_REPLACE;
        out->alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    } else if (mode == V9X_GL_BLEND_ENV) {
        /* ALPHA keeps the fragment's colour (white texels, MODULATE).
         * INTENSITY's alpha blend toward the environment alpha is not
         * expressible and takes the product. */
        out->color_op = base == V9X_GL_ALPHA ? V9X_R3D_ABI_COLOROP_MODULATE
                                             : V9X_R3D_ABI_COLOROP_BLEND;
        out->alpha_op = has_alpha ? V9X_R3D_ABI_ALPHAOP_MODULATE
                                  : V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    } else {
        out->color_op = V9X_R3D_ABI_COLOROP_MODULATE;
        out->alpha_op = has_alpha ? V9X_R3D_ABI_ALPHAOP_MODULATE
                                  : V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    }
}

/* The fields of each 16-bit layout, so a box filter can average each one
 * on its own. 1555's alpha bit survives only where all its texels had it. */
static const v9x_u32 v9x_gl_tex_fields_565[] = {
    0xf800ul, 0x07e0ul, 0x001ful, 0ul
};
static const v9x_u32 v9x_gl_tex_fields_1555[] = {
    0x8000ul, 0x7c00ul, 0x03e0ul, 0x001ful, 0ul
};
static const v9x_u32 v9x_gl_tex_fields_4444[] = {
    0xf000ul, 0x0f00ul, 0x00f0ul, 0x000ful, 0ul
};

/* The largest box a field sum holds in 32 bits: 65536 texels of 0xf800. */
#define V9X_GL_TEX_BOX_MAX 65536ul

static v9x_u32 v9x_gl_tex_shift_of(v9x_u32 power)
{
    v9x_u32 shift = 0ul;

    while (power > 1ul) {
        power >>= 1;
        ++shift;
    }
    return shift;
}

/* `source` (width x height) averaged over boxes of fx x fy into `out`
 * (width / fx x height / fy); the box sizes are powers of two. */
static void v9x_gl_tex_box(const v9x_u16 *source, v9x_u32 width,
                           v9x_u32 fx, v9x_u32 fy, const v9x_u32 *fields,
                           v9x_u16 *out, v9x_u32 out_width,
                           v9x_u32 out_height)
{
    v9x_u32 shift = v9x_gl_tex_shift_of(fx * fy);
    v9x_u32 x;
    v9x_u32 y;

    for (y = 0ul; y < out_height; ++y) {
        for (x = 0ul; x < out_width; ++x) {
            v9x_u32 texel = 0ul;
            v9x_u32 field;

            for (field = 0ul; fields[field] != 0ul; ++field) {
                v9x_u32 sum = 0ul;
                v9x_u32 bx;
                v9x_u32 by;

                for (by = 0ul; by < fy; ++by) {
                    const v9x_u16 *row = source + (y * fy + by) * width +
                                         x * fx;

                    for (bx = 0ul; bx < fx; ++bx) {
                        sum += (v9x_u32)row[bx] & fields[field];
                    }
                }
                texel |= (sum >> shift) & fields[field];
            }
            out[y * out_width + x] = (v9x_u16)texel;
        }
    }
}

/* v9x_gl_tex_fit for the texture named `name`, whose object keeps the
 * reduced copy. */
static void v9x_gl_tex_fit_named(V9X_GL_TEXTURES *textures, GLuint name,
                                 V9X_R3D_ABI_TEXTURE *texture,
                                 V9X_R3D_ABI_LEVEL *levels,
                                 v9x_u32 size_max)
{
    V9X_GL_TEXOBJ *object;
    const v9x_u32 *fields;
    v9x_u32 drop = 0ul;
    v9x_u32 level;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 out_width;
    v9x_u32 out_height;

    if (texture == 0 || levels == 0 || size_max == 0ul ||
        texture->storage != V9X_R3D_ABI_TEXTURE_CPU ||
        texture->level_count == 0ul ||
        (levels[0].width <= size_max && levels[0].height <= size_max)) {
        return;
    }

    /* The chain's own smaller levels first. */
    while (drop + 1ul < texture->level_count &&
           (levels[drop].width > size_max || levels[drop].height > size_max)) {
        ++drop;
    }
    if (drop != 0ul) {
        for (level = 0ul; level + drop < texture->level_count; ++level) {
            levels[level] = levels[level + drop];
        }
        texture->level_count -= drop;
    }
    if (levels[0].width <= size_max && levels[0].height <= size_max) {
        return;
    }

    /* One level still past it: halve both edges together until it fits,
     * from the copy on the object when that is current. */
    object = v9x_gl_texobj_find(textures, name);
    if (object == 0 || texture->level_count != 1ul) {
        return;
    }
    switch (texture->format) {
    case V9X_R3D_ABI_FORMAT_RGB565:   fields = v9x_gl_tex_fields_565; break;
    case V9X_R3D_ABI_FORMAT_ARGB1555: fields = v9x_gl_tex_fields_1555; break;
    case V9X_R3D_ABI_FORMAT_ARGB4444: fields = v9x_gl_tex_fields_4444; break;
    default:                          return;
    }
    width = levels[0].width;
    height = levels[0].height;
    out_width = width;
    out_height = height;
    while (out_width > size_max || out_height > size_max) {
        out_width = out_width > 1ul ? out_width / 2ul : 1ul;
        out_height = out_height > 1ul ? out_height / 2ul : 1ul;
    }
    if ((width / out_width) * (height / out_height) > V9X_GL_TEX_BOX_MAX) {
        return;
    }
    if (object->reduced == 0 || object->reduced_revision != object->revision ||
        object->reduced_limit != size_max) {
        if (object->reduced != 0) {
            textures->release(object->reduced);
        }
        object->reduced = (v9x_u16 *)textures->alloc(out_width * out_height *
                                                     2ul);
        if (object->reduced == 0) {
            return;
        }
        v9x_gl_tex_box((const v9x_u16 *)levels[0].pixels, width,
                       width / out_width, height / out_height, fields,
                       object->reduced, out_width, out_height);
        object->reduced_revision = object->revision;
        object->reduced_limit = size_max;
        object->reduced_width = out_width;
        object->reduced_height = out_height;
    }
    levels[0].pixels = object->reduced;
    levels[0].width = object->reduced_width;
    levels[0].height = object->reduced_height;
    levels[0].pitch = object->reduced_width * 2ul;
    levels[0].bytes = object->reduced_width * object->reduced_height * 2ul;
}

void v9x_gl_tex_fit(V9X_GL_TEXTURES *textures, v9x_u32 unit,
                    V9X_R3D_ABI_TEXTURE *texture,
                    V9X_R3D_ABI_LEVEL *levels, v9x_u32 size_max)
{
    if (unit >= V9X_GL_TEXTURE_UNITS) {
        return;
    }
    v9x_gl_tex_fit_named(textures, textures->units[unit].bound, texture,
                         levels, size_max);
}

void v9x_gl_tex_fit_cpu(V9X_GL_TEXTURES *textures, GLuint name,
                        V9X_R3D_ABI_TEXTURE *texture,
                        V9X_R3D_ABI_LEVEL *scratch)
{
    v9x_u32 level;

    if (texture == 0 || scratch == 0 ||
        texture->storage != V9X_R3D_ABI_TEXTURE_CPU ||
        texture->level_count == 0ul ||
        texture->level_count > V9X_GL_TEXTURE_LEVELS ||
        (texture->levels[0].width <= V9X_GL_TEXTURE_CPU_MAX &&
         texture->levels[0].height <= V9X_GL_TEXTURE_CPU_MAX)) {
        return;
    }
    for (level = 0ul; level < texture->level_count; ++level) {
        scratch[level] = texture->levels[level];
    }
    texture->levels = scratch;
    v9x_gl_tex_fit_named(textures, name, texture, scratch,
                         V9X_GL_TEXTURE_CPU_MAX);
}

const V9X_GL_TEXLEVEL *v9x_gl_tex_face_level(const V9X_GL_TEXOBJ *object,
                                             v9x_u32 face, v9x_u32 level)
{
    if (level >= V9X_GL_TEXTURE_LEVELS) {
        return 0;
    }
    return v9x_gl_texobj_level((V9X_GL_TEXOBJ *)object, (unsigned int)face,
                               (unsigned int)level);
}

/*
 * Cube completeness (ARB_texture_cube_map, 3.8.10 as it extends it): +X
 * complete as a 2D texture is, with a square level 0, and every other face
 * the same shape level for level. The base format is the object's, one
 * for all six faces, so it cannot differ between them here.
 */
v9x_u32 v9x_gl_tex_cube_complete(const V9X_GL_TEXOBJ *object)
{
    v9x_u32 count;
    v9x_u32 face;
    v9x_u32 level;

    if (object->faces == 0 ||
        object->levels[0].width != object->levels[0].height) {
        return 0ul;
    }
    count = v9x_gl_tex_complete(object);
    if (count == 0ul) {
        return 0ul;
    }
    for (face = 1ul; face < V9X_GL_CUBE_FACES; ++face) {
        for (level = 0ul; level < count; ++level) {
            const V9X_GL_TEXLEVEL *image =
                v9x_gl_tex_face_level(object, face, level);

            if (image == 0 || image->texels == 0 ||
                image->width != object->levels[level].width ||
                image->height != object->levels[level].height) {
                return 0ul;
            }
        }
    }
    return count;
}

V9X_GL_TEXOBJ *v9x_gl_tex_bound_cube(V9X_GL_TEXTURES *textures)
{
    V9X_GL_TEXOBJ *object = v9x_gl_texobj_find_cube(
        textures, V9X_GL_TEX_SELECTED(textures).bound_cube);

    return object != 0 ? object : &textures->default_cube_object;
}

V9X_GL_TEXOBJ *v9x_gl_tex_bound_object(V9X_GL_TEXTURES *textures)
{
    V9X_GL_TEXOBJ *object =
        v9x_gl_texobj_find(textures, V9X_GL_TEX_SELECTED(textures).bound);

    /* glBindTexture makes every name it binds an object, so only a
     * binding the tables lost could miss; the default stands in. */
    return object != 0 ? object : &textures->default_object;
}

void v9x_gl_textures_drop_hw(V9X_GL_TEXTURES *textures)
{
    v9x_u32 i;

    v9x_gl_texobj_free_hw(textures, &textures->default_object);
    for (i = 0ul; i < textures->capacity; ++i) {
        if (textures->objects[i].in_use) {
            v9x_gl_texobj_free_hw(textures, &textures->objects[i]);
        }
    }
}

void v9x_gl_tex_fragment_alpha_unused(V9X_R3D_ABI_TEXTURE *texture)
{
    /* Without alpha, only REPLACE needs the change: MODULATE with the
     * fragment's alpha is already the stage every engine has. */
    if (texture->format == V9X_R3D_ABI_FORMAT_RGB565) {
        if (texture->color_op == V9X_R3D_ABI_COLOROP_REPLACE &&
            texture->alpha_op == V9X_R3D_ABI_ALPHAOP_FRAGMENT) {
            texture->alpha_op = V9X_R3D_ABI_ALPHAOP_REPLACE;
        }
        return;
    }
    /* With alpha, REPLACE and MODULATE take the texel's: the DECAL and
     * MODULATE stages, which an engine without MODULATEALPHA (the ViRGE)
     * still has. The other colour ops read the alpha into the colour. */
    if (texture->color_op == V9X_R3D_ABI_COLOROP_REPLACE ||
        texture->color_op == V9X_R3D_ABI_COLOROP_MODULATE) {
        texture->alpha_op = V9X_R3D_ABI_ALPHAOP_REPLACE;
    }
}

int v9x_gl_tex_replace_as_modulate(V9X_R3D_ABI_TEXTURE *texture,
                                   const V9X_R3D_ABI_VERTEX *in,
                                   V9X_R3D_ABI_VERTEX *out, v9x_u32 count)
{
    v9x_u32 i;

    /* Only RGB565 is a texture without alpha to the engines: the Direct3D
     * core maps MODULATE beside the fragment's alpha to a texture op on it
     * alone (d3d_core.c, v9x_r3d_texture_op). */
    if (texture->format != V9X_R3D_ABI_FORMAT_RGB565 ||
        texture->color_op != V9X_R3D_ABI_COLOROP_REPLACE ||
        texture->alpha_op != V9X_R3D_ABI_ALPHAOP_FRAGMENT) {
        return 0;
    }
    texture->color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    for (i = 0ul; i < count; ++i) {
        out[i] = in[i];
        out[i].color |= 0x00FFFFFFul;
    }
    return 1;
}

V9X_GL_TEXOBJ *v9x_gl_tex_object(V9X_GL_TEXTURES *textures, GLuint name)
{
    return v9x_gl_texobj_find(textures, name);
}

v9x_u16 v9x_gl_tex_565_to_1555(v9x_u16 texel)
{
    v9x_u16 red = (v9x_u16)((texel >> 11) & 0x1Fu);
    v9x_u16 green = (v9x_u16)((texel >> 6) & 0x1Fu);
    v9x_u16 blue = (v9x_u16)(texel & 0x1Fu);

    return (v9x_u16)(0x8000u | (red << 10) | (green << 5) | blue);
}

v9x_u16 v9x_gl_tex_4444_to_1555(v9x_u16 texel)
{
    v9x_u16 red = (v9x_u16)((texel >> 8) & 0x0Fu);
    v9x_u16 green = (v9x_u16)((texel >> 4) & 0x0Fu);
    v9x_u16 blue = (v9x_u16)(texel & 0x0Fu);
    v9x_u16 alpha = (v9x_u16)((texel >> 15) & 1u);

    red = (v9x_u16)((red << 1) | (red >> 3));
    green = (v9x_u16)((green << 1) | (green >> 3));
    blue = (v9x_u16)((blue << 1) | (blue >> 3));
    return (v9x_u16)((alpha << 15) | (red << 10) | (green << 5) | blue);
}

int v9x_gl_tex_alpha_binary(V9X_GL_TEXOBJ *object)
{
    const V9X_GL_TEXLEVEL *level = &object->levels[0];
    v9x_u32 count;
    v9x_u32 i;
    v9x_u16 alpha;

    if (object->storage_format != V9X_R3D_ABI_FORMAT_ARGB4444 ||
        level->texels == 0) {
        return 0;
    }
    if (object->alpha_binary_for == object->revision + 1ul) {
        return object->alpha_binary;
    }
    object->alpha_binary = 1;
    count = level->width * level->height;
    for (i = 0ul; i < count; ++i) {
        alpha = (v9x_u16)(level->texels[i] & 0xF000u);
        if (alpha != 0u && alpha != 0xF000u) {
            object->alpha_binary = 0;
            break;
        }
    }
    object->alpha_binary_for = object->revision + 1ul;
    return object->alpha_binary;
}

v9x_u32 v9x_gl_tex_square_side(v9x_u32 width, v9x_u32 height,
                               v9x_u32 side_min, v9x_u32 side_max)
{
    v9x_u32 side = width > height ? width : height;

    if (side < side_min) {
        side = side_min;
    }
    return side > side_max ? 0ul : side;
}

void v9x_gl_tex_square_fill(const v9x_u16 *source, v9x_u32 source_pitch,
                            v9x_u32 width, v9x_u32 height, v9x_u16 *square,
                            v9x_u32 side, int clamp)
{
    v9x_u32 x;
    v9x_u32 y;

    for (y = 0ul; y < side; ++y) {
        v9x_u32 row = clamp ? (y < height ? y : height - 1ul) : y % height;
        const v9x_u16 *line = (const v9x_u16 *)((const v9x_u8 *)source +
                                                row * source_pitch);

        for (x = 0ul; x < side; ++x) {
            square[y * side + x] =
                line[clamp ? (x < width ? x : width - 1ul) : x % width];
        }
    }
}

void v9x_gl_tex_as_1555(V9X_R3D_ABI_TEXTURE *texture, int alpha_used)
{
    texture->format = V9X_R3D_ABI_FORMAT_ARGB1555;
    if (!alpha_used) {
        texture->alpha_op = V9X_R3D_ABI_ALPHAOP_REPLACE;
    } else if (texture->alpha_op == V9X_R3D_ABI_ALPHAOP_FRAGMENT) {
        texture->alpha_op = V9X_R3D_ABI_ALPHAOP_MODULATE;
    }
}

int v9x_gl_tex_dirty_rect(const V9X_GL_TEXOBJ *object, v9x_u32 copy_revision,
                          v9x_u32 level, V9X_GL_TEXRECT *rect)
{
    rect->left = rect->top = rect->right = rect->bottom = 0ul;
    /* Revisions only grow; a copy from before dirty_from missed an image
     * the rectangles do not describe. */
    if (object == 0 || level >= V9X_GL_TEXTURE_LEVELS ||
        copy_revision < object->dirty_from) {
        return 0;
    }
    if (copy_revision == object->revision) {
        return 1;
    }
    *rect = object->dirty[level];
    return 1;
}

void v9x_gl_tex_dirty_reset(V9X_GL_TEXOBJ *object)
{
    v9x_u32 level;

    object->dirty_from = object->revision;
    for (level = 0ul; level < V9X_GL_TEXTURE_LEVELS; ++level) {
        object->dirty[level].left = 0ul;
        object->dirty[level].top = 0ul;
        object->dirty[level].right = 0ul;
        object->dirty[level].bottom = 0ul;
    }
}
