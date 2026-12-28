/*
 * Builds the image the RTX 3080's secure loader reads. See the header.
 *
 * The layout is nouveau's (Linux master, read 2026-12-27):
 * ga102_acr_wpr_layout, _build and _build_lsb in subdev/acr/ga102.c, the
 * structures of include/nvfw/acr.h and flcn.h, and the readers of the files
 * in subdev/acr/lsfw.c, engine/gr/ga102.c and engine/sec2/ga102.c. The
 * contents are NVIDIA's and pass through unread.
 */
#include "velocity9x/ga102_wpr.h"

/* include/nvkm/subdev/acr.h: the processors' numbers. */
#define V9X_WPR_ID_GSP       1ul
#define V9X_WPR_ID_FECS      2ul
#define V9X_WPR_ID_GPCCS     3ul
#define V9X_WPR_ID_SEC2      7ul
#define V9X_WPR_ID_NONE      0xfffffffful

/* Every header starts with what it is, its version and its size. */
#define V9X_WPR_KIND_ENTRY   0x00020002ul
#define V9X_WPR_KIND_SHARED  0x00020003ul
#define V9X_WPR_KIND_HEADER  0x00020004ul
#define V9X_WPR_STATUS_COPY  1ul

/* 21 entries rounded up to 256 bytes, then 256 bytes of shared regions. */
#define V9X_WPR_SHARED       0x300ul
#define V9X_WPR_FIRST        0x400ul

/* struct lsb_header_v2, in bytes. */
#define V9X_LSB_BYTES        4944ul
#define V9X_LSB_SIGNATURE    8ul
#define V9X_LSB_SIG_BYTES    2248ul
#define V9X_LSB_SIG_VERSION  2176ul   /* in the signature */
#define V9X_LSB_FIELDS       2256ul
#define V9X_LSB_FMC          2328ul
#define V9X_LSB_FMC_SIG      2348ul
#define V9X_LSB_FMC_SIG_MAX  512ul

/* struct flcn_bl_dmem_desc_v2, padded to 256 bytes. */
#define V9X_BLD_BYTES        0x100ul
#define V9X_BLD_CONTEXT      32ul
#define V9X_BLD_CODE         36ul
#define V9X_BLD_CODE_OFFSET  44ul
#define V9X_BLD_CODE_BYTES   48ul
#define V9X_BLD_ENTRY        60ul
#define V9X_BLD_DATA         64ul
#define V9X_BLD_DATA_BYTES   72ul
#define V9X_BLD_ARGC         76ul
#define V9X_BLD_ARGV         80ul
#define V9X_SEC2_ARGV        0x01000000ul
#define V9X_SEC2_CONTEXT     6ul  /* FALCON_SEC2_DMAIDX_UCODE */

/* engine/gr/ga102.c: where each start-up program sits in code memory. */
#define V9X_FECS_ENTRY       0x7e00ul
#define V9X_GPCCS_ENTRY      0x3400ul
#define V9X_GPCCS_FLAGS      0x00000008ul  /* load by register writes */

/* Regions of NET_img. */
#define V9X_NET_FECS_DATA    0ul
#define V9X_NET_FECS_CODE    1ul
#define V9X_NET_GPCCS_DATA   2ul
#define V9X_NET_GPCCS_CODE   3ul

#define V9X_FUSES_SEC2       0x824140ul

/* One processor's program, as nouveau's nvkm_acr_lsfw describes it. */
struct v9x_wpr_program {
    v9x_u32 id;
    v9x_u32 boot_bytes;
    v9x_u32 boot_at;
    v9x_u32 app_start;
    v9x_u32 app_bytes;
    v9x_u32 entry;
    v9x_u32 code;
    v9x_u32 code_bytes;
    v9x_u32 data;
    v9x_u32 data_bytes;
    v9x_u32 code_at;
    v9x_u32 data_at;
    v9x_u32 flags;
    v9x_u32 context;
    v9x_u32 argc;
    v9x_u32 argv;
    v9x_u32 image_bytes;
};

struct v9x_wpr_work {
    const struct v9x_wpr_file *files;
    v9x_u32 *image;
    const char *bad;
};

static v9x_u32 v9x_wpr_align(v9x_u32 value, v9x_u32 to)
{
    return (value + to - 1ul) & ~(to - 1ul);
}

/* A dword of a file. Offsets come from the files, so each is checked; the
 * first bad one is kept and everything after it is discarded. */
static v9x_u32 v9x_wpr_at(struct v9x_wpr_work *work, v9x_u16 file,
                          v9x_u32 offset)
{
    const struct v9x_wpr_file *from = &work->files[file];

    if ((offset & 3ul) != 0ul || from->bytes < 4ul ||
        offset > from->bytes - 4ul) {
        if (work->bad == 0) {
            work->bad = "an offset outside its file";
        }
        return 0ul;
    }
    return from->words[offset / 4ul];
}

static void v9x_wpr_put(struct v9x_wpr_work *work, v9x_u32 offset,
                        v9x_u32 value)
{
    if (work->bad == 0 && offset <= V9X_WPR_BYTES - 4ul) {
        work->image[offset / 4ul] = value;
    }
}

static void v9x_wpr_copy(struct v9x_wpr_work *work, v9x_u32 to,
                         v9x_u16 file, v9x_u32 from, v9x_u32 bytes)
{
    const struct v9x_wpr_file *source = &work->files[file];
    v9x_u32 index;

    if (work->bad != 0) {
        return;
    }
    if (((to | from | bytes) & 3ul) != 0ul || from > source->bytes ||
        bytes > source->bytes - from || to > V9X_WPR_BYTES ||
        bytes > V9X_WPR_BYTES - to) {
        work->bad = "a part outside its file or the image";
        return;
    }
    for (index = 0ul; index < bytes / 4ul; ++index) {
        work->image[to / 4ul + index] = source->words[from / 4ul + index];
    }
}

/* A region of NET_img by number. */
static v9x_u32 v9x_wpr_region(struct v9x_wpr_work *work, v9x_u32 number,
                              v9x_u32 *bytes)
{
    v9x_u32 count = v9x_wpr_at(work, V9X_WPR_NET, 4ul);
    v9x_u32 index;
    v9x_u32 at;

    if (count > 256ul) {
        count = 0ul;
    }
    for (index = 0ul; index < count; ++index) {
        at = 8ul + index * 12ul;
        if (v9x_wpr_at(work, V9X_WPR_NET, at) == number) {
            *bytes = v9x_wpr_at(work, V9X_WPR_NET, at + 4ul);
            return v9x_wpr_at(work, V9X_WPR_NET, at + 8ul);
        }
    }
    if (work->bad == 0) {
        work->bad = "a region missing from NET_img";
    }
    *bytes = 0ul;
    return 0ul;
}

/* nvkm_acr_lsfw_load_bl_sig_net: start-up program, code, data. */
static void v9x_wpr_graphics(struct v9x_wpr_work *work,
                             struct v9x_wpr_program *program, v9x_u32 to,
                             v9x_u16 boot_file, v9x_u32 code_region,
                             v9x_u32 data_region)
{
    v9x_u32 code;
    v9x_u32 data;
    v9x_u32 code_bytes;
    v9x_u32 data_bytes;

    code = v9x_wpr_region(work, code_region, &code_bytes);
    data = v9x_wpr_region(work, data_region, &data_bytes);
    if (code_bytes > V9X_WPR_BYTES || data_bytes > V9X_WPR_BYTES) {
        work->bad = "a region too large";
        return;
    }
    program->boot_bytes =
        v9x_wpr_align(v9x_wpr_at(work, boot_file, 16ul), 256ul);
    program->app_start = program->boot_bytes;
    program->code_bytes = v9x_wpr_align(code_bytes, 256ul);
    program->data = program->code_bytes;
    program->data_bytes = v9x_wpr_align(data_bytes, 256ul);
    program->app_bytes = program->code_bytes + program->data_bytes;
    program->image_bytes = program->boot_bytes + program->app_bytes;
    v9x_wpr_copy(work, to, boot_file, v9x_wpr_at(work, boot_file, 12ul),
                 program->boot_bytes);
    v9x_wpr_copy(work, to + program->app_start, V9X_WPR_NET, code,
                 code_bytes);
    v9x_wpr_copy(work, to + program->app_start + program->data,
                 V9X_WPR_NET, data, data_bytes);
}

/* nvkm_acr_lsfw_load_sig_image_desc_v2: struct nvfw_ls_desc_v2. */
static void v9x_wpr_sec2(struct v9x_wpr_work *work,
                         struct v9x_wpr_program *program, v9x_u32 to)
{
    if (v9x_wpr_at(work, V9X_WPR_SEC2_DESC, 80ul) != 1ul) {
        work->bad = "SEC2's start-up program not marked secure";
        return;
    }
    program->boot_bytes =
        v9x_wpr_align(v9x_wpr_at(work, V9X_WPR_SEC2_DESC, 88ul), 256ul);
    program->boot_at = v9x_wpr_at(work, V9X_WPR_SEC2_DESC, 92ul);
    program->app_start = v9x_wpr_at(work, V9X_WPR_SEC2_DESC, 100ul);
    program->app_bytes =
        v9x_wpr_align(v9x_wpr_at(work, V9X_WPR_SEC2_DESC, 104ul), 256ul);
    program->code_at = v9x_wpr_at(work, V9X_WPR_SEC2_DESC, 108ul);
    program->entry = v9x_wpr_at(work, V9X_WPR_SEC2_DESC, 112ul);
    program->data_at = v9x_wpr_at(work, V9X_WPR_SEC2_DESC, 116ul);
    program->code = v9x_wpr_at(work, V9X_WPR_SEC2_DESC, 120ul);
    program->code_bytes = v9x_wpr_at(work, V9X_WPR_SEC2_DESC, 124ul);
    program->data = v9x_wpr_at(work, V9X_WPR_SEC2_DESC, 128ul);
    program->data_bytes = v9x_wpr_at(work, V9X_WPR_SEC2_DESC, 132ul);
    program->image_bytes = work->files[V9X_WPR_SEC2_IMAGE].bytes;
    v9x_wpr_copy(work, to, V9X_WPR_SEC2_IMAGE, 0ul, program->image_bytes);
}

v9x_u32 v9x_ga102_wpr_fuse_register(const struct v9x_wpr_file *files)
{
    struct v9x_wpr_work work;
    v9x_u32 header;
    v9x_u32 meta;
    v9x_u32 ucode;

    work.files = files;
    work.image = 0;
    work.bad = 0;
    header = v9x_wpr_at(&work, V9X_WPR_SEC2_HSBL, 12ul);
    meta = v9x_wpr_at(&work, V9X_WPR_SEC2_HSBL, header + 16ul);
    ucode = v9x_wpr_at(&work, V9X_WPR_SEC2_HSBL, meta + 8ul);
    /* ga100_flcn_fw_signature: engine 1 is SEC2, 16 programs. */
    if (work.bad != 0 ||
        v9x_wpr_at(&work, V9X_WPR_SEC2_HSBL, meta + 4ul) != 1ul ||
        ucode == 0ul || ucode > 16ul) {
        return 0ul;
    }
    return V9X_FUSES_SEC2 + (ucode - 1ul) * 4ul;
}

/* The signature of SEC2's start-up program for this card's fuse, and what
 * the loader hands the processor with it. */
static void v9x_wpr_sign_sec2(struct v9x_wpr_work *work, v9x_u32 lsb,
                              v9x_u32 fuse, struct v9x_wpr_layout *layout)
{
    v9x_u32 header = v9x_wpr_at(work, V9X_WPR_SEC2_HSBL, 12ul);
    v9x_u32 count = v9x_wpr_at(work, V9X_WPR_SEC2_HSBL,
                               v9x_wpr_at(work, V9X_WPR_SEC2_HSBL,
                                          header + 24ul));
    v9x_u32 meta = v9x_wpr_at(work, V9X_WPR_SEC2_HSBL, header + 16ul);
    v9x_u32 first = v9x_wpr_at(work, V9X_WPR_SEC2_HSBL, header) +
                    v9x_wpr_at(work, V9X_WPR_SEC2_HSBL,
                               v9x_wpr_at(work, V9X_WPR_SEC2_HSBL,
                                          header + 12ul));
    v9x_u32 file_version = v9x_wpr_at(work, V9X_WPR_SEC2_HSBL, meta);
    v9x_u32 version = 0ul;
    v9x_u32 each;

    if (work->bad != 0 || count == 0ul || count > 32ul) {
        work->bad = "SEC2's signatures";
        return;
    }
    each = v9x_wpr_at(work, V9X_WPR_SEC2_HSBL, header + 4ul) / count;
    while (fuse != 0ul) {
        ++version;
        fuse >>= 1;
    }
    if (version > file_version) {
        work->bad = "SEC2's program too old for this card";
        return;
    }
    layout->sec2_signature = version == 0ul ? count - 1ul :
                                              file_version - version;
    if (layout->sec2_signature >= count || each > V9X_LSB_FMC_SIG_MAX) {
        work->bad = "no SEC2 signature for this card";
        return;
    }
    v9x_wpr_put(work, lsb + V9X_LSB_FMC, 1ul);
    v9x_wpr_put(work, lsb + V9X_LSB_FMC + 4ul, 0x00010000ul);
    v9x_wpr_put(work, lsb + V9X_LSB_FMC + 8ul,
                v9x_wpr_at(work, V9X_WPR_SEC2_HSBL, meta + 4ul));
    v9x_wpr_put(work, lsb + V9X_LSB_FMC + 12ul,
                v9x_wpr_at(work, V9X_WPR_SEC2_HSBL, meta + 8ul));
    v9x_wpr_put(work, lsb + V9X_LSB_FMC + 16ul, file_version);
    v9x_wpr_copy(work, lsb + V9X_LSB_FMC_SIG, V9X_WPR_SEC2_HSBL,
                 first + layout->sec2_signature * each, each);
}

/* The header of one program, its signature and its start-up data. */
static void v9x_wpr_describe(struct v9x_wpr_work *work,
                             const struct v9x_wpr_program *program,
                             v9x_u16 signature, v9x_u32 base, v9x_u32 lsb,
                             v9x_u32 at, v9x_u32 bld)
{
    v9x_u32 fields = lsb + V9X_LSB_FIELDS;
    v9x_u32 ucode = v9x_wpr_align(program->data, 256ul) +
                    program->boot_bytes;
    v9x_u32 app = base + at + program->app_start;

    if (work->files[signature].bytes != V9X_LSB_SIG_BYTES) {
        work->bad = "a signature of the wrong size";
        return;
    }
    v9x_wpr_put(work, lsb, V9X_WPR_KIND_HEADER);
    v9x_wpr_put(work, lsb + 4ul, V9X_LSB_BYTES);
    v9x_wpr_copy(work, lsb + V9X_LSB_SIGNATURE, signature, 0ul,
                 V9X_LSB_SIG_BYTES);
    v9x_wpr_put(work, fields, at);
    v9x_wpr_put(work, fields + 4ul, ucode);
    v9x_wpr_put(work, fields + 8ul,
                program->app_bytes + program->boot_bytes - ucode);
    v9x_wpr_put(work, fields + 12ul, program->boot_bytes);
    v9x_wpr_put(work, fields + 16ul, program->boot_at);
    v9x_wpr_put(work, fields + 20ul, bld);
    v9x_wpr_put(work, fields + 24ul, V9X_BLD_BYTES);
    v9x_wpr_put(work, fields + 32ul, program->app_start + program->code);
    v9x_wpr_put(work, fields + 36ul,
                v9x_wpr_align(program->code_bytes, 256ul));
    v9x_wpr_put(work, fields + 40ul, program->app_start + program->data);
    v9x_wpr_put(work, fields + 44ul,
                v9x_wpr_align(program->data_bytes, 256ul));
    v9x_wpr_put(work, fields + 48ul, program->code_at);
    v9x_wpr_put(work, fields + 52ul, program->data_at);
    v9x_wpr_put(work, fields + 56ul, program->flags);

    v9x_wpr_put(work, bld + V9X_BLD_CONTEXT, program->context);
    v9x_wpr_put(work, bld + V9X_BLD_CODE, app);
    v9x_wpr_put(work, bld + V9X_BLD_CODE_OFFSET, program->code);
    v9x_wpr_put(work, bld + V9X_BLD_CODE_BYTES, program->code_bytes);
    v9x_wpr_put(work, bld + V9X_BLD_ENTRY, program->entry);
    v9x_wpr_put(work, bld + V9X_BLD_DATA, app + program->data);
    v9x_wpr_put(work, bld + V9X_BLD_DATA_BYTES, program->data_bytes);
    v9x_wpr_put(work, bld + V9X_BLD_ARGC, program->argc);
    v9x_wpr_put(work, bld + V9X_BLD_ARGV, program->argv);
}

const char *v9x_ga102_wpr_build(const struct v9x_wpr_file *files,
                                v9x_u32 base, v9x_u32 fuse,
                                v9x_u32 *image,
                                struct v9x_wpr_layout *layout)
{
    static const v9x_u32 ids[V9X_WPR_ENTRIES] = {
        V9X_WPR_ID_FECS, V9X_WPR_ID_GPCCS, V9X_WPR_ID_SEC2
    };
    static const v9x_u16 signatures[V9X_WPR_ENTRIES] = {
        V9X_WPR_FECS_SIG, V9X_WPR_GPCCS_SIG, V9X_WPR_SEC2_SIG
    };
    struct v9x_wpr_work work;
    struct v9x_wpr_program program;
    v9x_u32 at = V9X_WPR_FIRST;
    v9x_u32 entry;
    v9x_u32 index;
    v9x_u32 clear;

    work.files = files;
    work.image = image;
    work.bad = 0;
    for (index = 0ul; index < V9X_WPR_BYTES / 4ul; ++index) {
        image[index] = 0ul;
    }
    v9x_wpr_put(&work, V9X_WPR_SHARED, V9X_WPR_KIND_SHARED);
    v9x_wpr_put(&work, V9X_WPR_SHARED + 4ul, 20ul);
    v9x_wpr_put(&work, V9X_WPR_SHARED + 8ul, V9X_WPR_ID_NONE);

    for (index = 0ul; index < V9X_WPR_ENTRIES; ++index) {
        for (clear = 0ul; clear < sizeof(program) / 4ul; ++clear) {
            ((v9x_u32 *)&program)[clear] = 0ul;
        }
        program.id = ids[index];
        layout->header[index] = v9x_wpr_align(at, 256ul);
        layout->program[index] =
            v9x_wpr_align(layout->header[index] + V9X_LSB_BYTES, 4096ul);
        if (program.id == V9X_WPR_ID_FECS) {
            program.boot_at = V9X_FECS_ENTRY;
            v9x_wpr_graphics(&work, &program, layout->program[index],
                             V9X_WPR_FECS_BL, V9X_NET_FECS_CODE,
                             V9X_NET_FECS_DATA);
        } else if (program.id == V9X_WPR_ID_GPCCS) {
            program.boot_at = V9X_GPCCS_ENTRY;
            program.flags = V9X_GPCCS_FLAGS;
            v9x_wpr_graphics(&work, &program, layout->program[index],
                             V9X_WPR_GPCCS_BL, V9X_NET_GPCCS_CODE,
                             V9X_NET_GPCCS_DATA);
        } else {
            program.context = V9X_SEC2_CONTEXT;
            program.argc = 1ul;
            program.argv = V9X_SEC2_ARGV;
            v9x_wpr_sec2(&work, &program, layout->program[index]);
        }
        if (work.bad != 0) {
            return work.bad;
        }
        layout->start[index] = v9x_wpr_align(
            layout->program[index] + program.image_bytes, 256ul);
        at = layout->start[index] + V9X_BLD_BYTES;
        if (at > V9X_WPR_BYTES) {
            return "programs larger than the region";
        }
        v9x_wpr_describe(&work, &program, signatures[index], base,
                         layout->header[index], layout->program[index],
                         layout->start[index]);

        entry = index * V9X_WPR_ENTRY_BYTES;
        v9x_wpr_put(&work, entry, V9X_WPR_KIND_ENTRY);
        v9x_wpr_put(&work, entry + 4ul, V9X_WPR_ENTRY_BYTES);
        v9x_wpr_put(&work, entry + V9X_WPR_ENTRY_FALCON, program.id);
        v9x_wpr_put(&work, entry + 12ul, layout->header[index]);
        v9x_wpr_put(&work, entry + 16ul, V9X_WPR_ID_GSP);
        v9x_wpr_put(&work, entry + 20ul, 1ul);
        v9x_wpr_put(&work, entry + 24ul,
                    v9x_wpr_at(&work, signatures[index],
                               V9X_LSB_SIG_VERSION));
        v9x_wpr_put(&work, entry + V9X_WPR_ENTRY_STATUS,
                    V9X_WPR_STATUS_COPY);
    }
    v9x_wpr_sign_sec2(&work, layout->header[2], fuse, layout);

    /* The end: the last entry again without a processor, as nouveau. */
    entry = V9X_WPR_ENTRIES * V9X_WPR_ENTRY_BYTES;
    for (index = 0ul; index < V9X_WPR_ENTRY_BYTES; index += 4ul) {
        v9x_wpr_put(&work, entry + index,
                    image[(entry - V9X_WPR_ENTRY_BYTES + index) / 4ul]);
    }
    v9x_wpr_put(&work, entry + V9X_WPR_ENTRY_FALCON, V9X_WPR_ID_NONE);
    layout->used = at;
    return work.bad;
}
