/*
 * V9XGAFW.EXE: whether a GeForce RTX 3080 (GA102) runs a file NVIDIA signed
 * when Windows 98 hands it over. "What 3D would need" in
 * docs\plans\nvidia-ga102-rtx3080.md.
 *
 * The first file nouveau runs on this chip is nvdec/scrubber.bin: the video
 * decoder's small processor (a "falcon") checks its signature, runs it, and
 * it unlocks the memory range the BIOS left protected. Its success is one
 * bit, 1FA80Ch bit 4, that only the signed file can clear, and it involves
 * neither the graphics engine nor the display. If this does not run,
 * nothing later in the chain can.
 *
 *   /state   reads the processors, the fuses and the protection. No writes.
 *   /scrub   /state, then loads SCRUBBER.BIN from the program's folder,
 *            starts it and reads what it left. Writes the card.
 *   /parse   reads SCRUBBER.BIN and reports its layout. Any machine.
 *   /load    loads the VxD with an empty list. Any machine; without the
 *            card the VxD must say it found none.
 *
 * SCRUBBER.BIN is NVIDIA's, under linux-firmware's LICENCE.nvidia: it is not
 * in this repository and not ours to hand out. The program changes nothing
 * in it but the place for the signature, as nouveau does.
 *
 * The steps are nouveau's (Linux master, read 2026-12-27): nvkm_falcon_reset
 * (falcon/gm200.c), ga102_flcn_fw_load and ga102_flcn_fw_boot
 * (falcon/ga102.c), the signature choice of falcon/ga100.c. Writes
 * C:\V9XDIAG\V9XGAFW.INI, and V9XGAFW.LOG through the disk cache, so a hang
 * leaves the step it happened in.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/types.h"
#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_GAFW_PATH        V9X_DIAG_PATH("V9XGAFW.INI")
#define V9X_GAFW_LOG         V9X_DIAG_PATH("V9XGAFW.LOG")
#define V9X_GAFW_VXD         "\\\\.\\GAFW.VXD"
#define V9X_GA102_ID         0x221610deul

/* The op list and result, as ga102_firmware_probe.asm lays them out. */
#define V9X_GAFW_MAGIC       0x57464147ul
#define V9X_GAFW_RUN         1u
#define V9X_GAFW_OP_MAX      512u
#define V9X_GAFW_BLOCK       0x4000u
#define V9X_GAFW_DATA        0x8000u
#define V9X_GAFW_HEADER      16u

#define V9X_OP_MMIO_READ     1ul
#define V9X_OP_MMIO_WRITE    2ul
#define V9X_OP_VRAM_DATA     3ul
#define V9X_OP_VRAM_BLOCK    6ul
#define V9X_OP_WAIT_MMIO     7ul
#define V9X_OP_DELAY         9ul
#define V9X_OP_SOURCE        10ul
#define V9X_OP_RESET         11ul
#define V9X_OP_TIMEOUT       0xfffffffful

#define V9X_ST_FOUND         0x00000001ul
#define V9X_ST_COMPLETE      0x00000010ul

struct v9x_gafw_request {
    v9x_u32 count;
    v9x_u32 ops[V9X_GAFW_OP_MAX][4];
    v9x_u32 data_count;
    v9x_u32 data[V9X_GAFW_DATA];
};

struct v9x_gafw_result {
    v9x_u32 magic;
    v9x_u32 status;
    v9x_u32 id;
    v9x_u32 bar0;
    v9x_u32 unused[2];
    v9x_u32 boot0;
    v9x_u32 done;
    v9x_u32 refused_at;
    v9x_u32 config;
    v9x_u32 block_used;
    v9x_u32 buffer_phys;
    v9x_u32 reserved[4];
    v9x_u32 results[V9X_GAFW_OP_MAX];
    v9x_u32 block[V9X_GAFW_BLOCK];
};

typedef char v9x_gafw_header_matches[
    offsetof(struct v9x_gafw_result, results) ==
    sizeof(DWORD) * V9X_GAFW_HEADER ? 1 : -1];

/* The protection register, and the bit the file clears (tu102_fb.c). */
#define V9X_MEM_LOCK         0x1fa80cul
#define V9X_MEM_LOCKED       0x00000010ul
#define V9X_PMC_ENGINES      0x000600ul
#define V9X_NVDEC_BIT        0x00008000ul

/* A processor's registers, from its base and from its second block, which
 * for NVDEC is at + 1C00h (engine/nvdec/ga102.c). */
#define V9X_NVDEC            0x848000ul
#define V9X_NVDEC_2          (V9X_NVDEC + 0x1c00ul)
#define V9X_FL_IRQMCLR       0x014ul
#define V9X_FL_MAILBOX0      0x040ul
#define V9X_FL_MAILBOX1      0x044ul
#define V9X_FL_ITFEN         0x048ul
#define V9X_FL_IDENTITY      0x084ul
#define V9X_FL_HWCFG2        0x0f4ul
#define V9X_FL_CPUCTL        0x100ul
#define V9X_FL_BOOTVEC       0x104ul
#define V9X_FL_HWCFG         0x108ul
#define V9X_FL_DMACTL        0x10cul
#define V9X_FL_DMA_DEST      0x114ul
#define V9X_FL_DMA_COMMAND   0x118ul
#define V9X_FL_DMA_OFFSET    0x11cul
#define V9X_FL_DMA_HIGH      0x128ul
#define V9X_FL_SCTL          0x240ul
#define V9X_FL_TARGET        0x600ul
#define V9X_FL_624           0x624ul
#define V9X_F2_ALGORITHM     0x180ul
#define V9X_F2_UCODE         0x198ul
#define V9X_F2_ENGINE        0x19cul
#define V9X_F2_SIGNATURE     0x210ul

#define V9X_FL_MEM_CLEARING  0x00001000ul
#define V9X_FL_START         0x00000002ul
#define V9X_FL_HALTED        0x00000010ul
#define V9X_FL_DMA_IDLE      0x00000002ul
/* 256 bytes a transfer; into code memory, marked secure; into data. */
#define V9X_DMA_BYTES        256ul
#define V9X_DMA_CODE         0x00000614ul
#define V9X_DMA_DATA         0x00000600ul
/* Physical addresses, coherent system memory. */
#define V9X_TARGET_MASK      0x00010007ul
#define V9X_TARGET_SYSTEM    0x00000005ul

/* What the file must say it is: NVDEC's, file 14. */
#define V9X_FW_MAGIC         0x000010deul
#define V9X_FW_ENGINE        4ul
#define V9X_FW_UCODE         14ul
#define V9X_FW_FUSES         0x824100ul
#define V9X_FW_FILE_MAX      0x10000ul

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

static struct v9x_gafw_request v9x_request;
static struct v9x_gafw_result v9x_result;
static v9x_u32 v9x_file[V9X_FW_FILE_MAX / 4ul];

static HANDLE v9x_device = INVALID_HANDLE_VALUE;
static DWORD v9x_config;

/* The file's layout, all offsets in it checked against its size. */
static struct {
    DWORD bytes;
    DWORD image;            /* where the image starts in the file */
    DWORD image_bytes;
    DWORD signatures;       /* the first, in the file */
    DWORD signature_bytes;  /* of one */
    DWORD signature_count;
    DWORD signature_at;     /* where one goes, in the image */
    DWORD code;             /* in the image */
    DWORD code_bytes;
    DWORD data;             /* in the image */
    DWORD data_bytes;
    DWORD fuse_version;
    DWORD engine;
    DWORD ucode;
} v9x_fw;

/* ---- Text, the INI and the log. ---- */

static void v9x_hex(char *text, DWORD value, int digits)
{
    static const char hex[] = "0123456789ABCDEF";
    int index;

    for (index = 0; index < digits; ++index) {
        text[index] = hex[(value >> ((digits - 1 - index) * 4)) & 15ul];
    }
    text[digits] = '\0';
}

static void v9x_decimal(char *text, DWORD value)
{
    char digits[11];
    int count = 0;
    int at = 0;

    do {
        digits[count++] = (char)('0' + (int)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul);
    while (count != 0) {
        text[at++] = digits[--count];
    }
    text[at] = '\0';
}

/* Written through and committed: what survives the machine stopping. */
static void v9x_log(const char *what, const char *step)
{
    HANDLE file;
    DWORD written;
    char line[160];
    char tick[12];

    if (lstrlenA(what) + lstrlenA(step) + 16 > (int)sizeof(line)) {
        return;
    }
    file = CreateFileA(V9X_GAFW_LOG, GENERIC_WRITE, 0, 0, OPEN_ALWAYS,
                       FILE_FLAG_WRITE_THROUGH, 0);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    v9x_decimal(tick, GetTickCount());
    lstrcpyA(line, tick);
    lstrcatA(line, " ");
    lstrcatA(line, what);
    lstrcatA(line, " ");
    lstrcatA(line, step);
    lstrcatA(line, "\r\n");
    SetFilePointer(file, 0, 0, FILE_END);
    WriteFile(file, line, (DWORD)lstrlenA(line), &written, 0);
    FlushFileBuffers(file);
    CloseHandle(file);
}

static void v9x_text(const char *section, const char *key, const char *value)
{
    char name[48];

    WritePrivateProfileStringA(section, key, value, V9X_GAFW_PATH);
    if (lstrlenA(section) + lstrlenA(key) + 2 > (int)sizeof(name)) {
        return;
    }
    lstrcpyA(name, section);
    lstrcatA(name, ".");
    lstrcatA(name, key);
    v9x_log(name, value);
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    v9x_text(section, key, text);
}

static void v9x_number(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_decimal(text, value);
    v9x_text(section, key, text);
}

static void v9x_end(const char *result, UINT code)
{
    v9x_text("Report", "Result", result);
    WritePrivateProfileStringA(0, 0, 0, V9X_GAFW_PATH);
    if (v9x_device != INVALID_HANDLE_VALUE) {
        CloseHandle(v9x_device);
    }
    ExitProcess(code);
}

static int v9x_switch_given(const char *switch_text)
{
    const char *line = GetCommandLineA();
    int length = lstrlenA(switch_text);

    while (*line != '\0') {
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, line,
                           length, switch_text, length) == CSTR_EQUAL) {
            return 1;
        }
        ++line;
    }
    return 0;
}

static DWORD v9x_config_read(DWORD device, DWORD offset)
{
    DWORD saved;
    DWORD value;

    saved = v9x_inpd(0x0cf8u);
    v9x_outpd(0x0cf8u, device | (offset & 0xfcul));
    value = v9x_inpd(0x0cfcu);
    v9x_outpd(0x0cf8u, saved);
    return value;
}

/* ---- The op list. ---- */

static void v9x_begin(void)
{
    v9x_request.count = 0ul;
    v9x_request.data_count = 0ul;
}

/* Returns the op's index, for reading its result after the run. */
static DWORD v9x_op(DWORD op, DWORD a, DWORD b, DWORD c)
{
    DWORD at = v9x_request.count;

    if (at >= V9X_GAFW_OP_MAX) {
        v9x_end("TOO-MANY-OPS", 9u);
    }
    v9x_request.ops[at][0] = op;
    v9x_request.ops[at][1] = a;
    v9x_request.ops[at][2] = b;
    v9x_request.ops[at][3] = c;
    ++v9x_request.count;
    return at;
}

static DWORD v9x_read(DWORD offset)
{
    return v9x_op(V9X_OP_MMIO_READ, offset, 0ul, 0ul);
}

static void v9x_write(DWORD offset, DWORD value)
{
    v9x_op(V9X_OP_MMIO_WRITE, offset, value, 0ul);
}

static DWORD v9x_wait(DWORD offset, DWORD mask, DWORD value)
{
    return v9x_op(V9X_OP_WAIT_MMIO, offset, mask, value);
}

static void v9x_vram_data(DWORD offset, const v9x_u32 *words, DWORD count)
{
    DWORD first = v9x_request.data_count;
    DWORD index;

    if (first + count > V9X_GAFW_DATA) {
        v9x_end("TOO-MUCH-DATA", 9u);
    }
    for (index = 0ul; index < count; ++index) {
        v9x_request.data[first + index] = words[index];
    }
    v9x_request.data_count = first + count;
    v9x_op(V9X_OP_VRAM_DATA, offset, first, count);
}

static DWORD v9x_value(DWORD op)
{
    return v9x_result.results[op];
}

/* Runs the list. The step's name reaches the disk first. */
static void v9x_run(const char *stage)
{
    DWORD returned = 0ul;

    v9x_text("Report", "Stage", stage);
    if (!DeviceIoControl(v9x_device, V9X_GAFW_RUN, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0) ||
        returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_GAFW_MAGIC) {
        v9x_end("DIOC-FAILED", 2u);
    }
    v9x_key("Report", "Status", v9x_result.status);
    if (v9x_config != 0ul &&
        v9x_config_read(v9x_config, 0ul) != V9X_GA102_ID) {
        v9x_end("CARD-LOST", 3u);
    }
    if ((v9x_result.status & V9X_ST_COMPLETE) == 0ul) {
        v9x_number("Report", "RefusedAt", v9x_result.refused_at);
        v9x_key("Report", "RefusedOp",
                v9x_request.ops[v9x_result.refused_at][1]);
        v9x_end("REFUSED", 4u);
    }
}

static void v9x_open(void)
{
    DWORD bus;
    DWORD slot;
    DWORD address;

    for (bus = 0ul; bus < 16ul && v9x_config == 0ul; ++bus) {
        for (slot = 0ul; slot < 32ul; ++slot) {
            address = 0x80000000ul | (bus << 16) | (slot << 11);
            if (v9x_config_read(address, 0ul) == V9X_GA102_ID) {
                v9x_config = address;
                break;
            }
        }
    }
    if (v9x_config == 0ul) {
        v9x_end("NO-GA102", 1u);
    }
    v9x_key("Report", "Config", v9x_config);
    v9x_device = CreateFileA(V9X_GAFW_VXD, 0, 0, 0, CREATE_NEW,
                             FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (v9x_device == INVALID_HANDLE_VALUE) {
        v9x_key("Report", "LoadError", GetLastError());
        v9x_end("VXD-LOAD-FAILED", 2u);
    }
}

/* ---- The file. ---- */

/* The dword at a byte offset, or the end of the program: every offset in
 * the file comes from the file. */
static DWORD v9x_at(DWORD offset)
{
    if ((offset & 3ul) != 0ul || offset > v9x_fw.bytes ||
        v9x_fw.bytes - offset < 4ul) {
        v9x_key("File", "BadOffset", offset);
        v9x_end("BAD-FILE", 5u);
    }
    return v9x_file[offset / 4ul];
}

static void v9x_need(int good, const char *what)
{
    if (!good) {
        v9x_text("File", "Bad", what);
        v9x_end("BAD-FILE", 5u);
    }
}

/* count bytes from start lie inside limit. */
static int v9x_inside(DWORD start, DWORD count, DWORD limit)
{
    return start <= limit && count <= limit - start;
}

/* The container nouveau's nvkm_falcon_fw_ctor_hs_v2 reads. */
static void v9x_load_file(void)
{
    char path[MAX_PATH];
    HANDLE file;
    DWORD header;
    DWORD load;
    DWORD meta;
    DWORD sum = 0ul;
    DWORD index;
    int length;

    length = (int)GetModuleFileNameA(0, path, sizeof(path));
    while (length > 0 && path[length - 1] != '\\') {
        --length;
    }
    if (length == 0 || length + 13 > (int)sizeof(path)) {
        v9x_end("NO-FILE", 5u);
    }
    lstrcpyA(path + length, "SCRUBBER.BIN");
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING,
                       0, 0);
    if (file == INVALID_HANDLE_VALUE) {
        v9x_end("NO-FILE", 5u);
    }
    if (GetFileSize(file, 0) > sizeof(v9x_file) ||
        !ReadFile(file, v9x_file, sizeof(v9x_file), &v9x_fw.bytes, 0)) {
        CloseHandle(file);
        v9x_end("BAD-FILE", 5u);
    }
    CloseHandle(file);
    for (index = 0ul; index < v9x_fw.bytes / 4ul; ++index) {
        sum = ((sum << 1) | (sum >> 31)) ^ v9x_file[index];
    }
    v9x_number("File", "Bytes", v9x_fw.bytes);
    v9x_key("File", "Sum", sum);

    v9x_need(v9x_at(0ul) == V9X_FW_MAGIC, "magic");
    header = v9x_at(12ul);
    v9x_fw.image = v9x_at(16ul);
    v9x_fw.image_bytes = v9x_at(20ul);
    v9x_need((v9x_fw.image & 3ul) == 0ul &&
             v9x_inside(v9x_fw.image, v9x_fw.image_bytes, v9x_fw.bytes) &&
             v9x_fw.image_bytes <= V9X_FW_FILE_MAX, "image");
    v9x_fw.signature_at = v9x_at(v9x_at(header + 8ul));
    v9x_fw.signature_count = v9x_at(v9x_at(header + 24ul));
    v9x_need(v9x_fw.signature_count != 0ul &&
             v9x_fw.signature_count <= 32ul, "signature count");
    v9x_fw.signature_bytes = v9x_at(header + 4ul) / v9x_fw.signature_count;
    v9x_fw.signatures = v9x_at(header) + v9x_at(v9x_at(header + 12ul));
    v9x_need((v9x_fw.signatures & 3ul) == 0ul &&
             (v9x_fw.signature_at & 3ul) == 0ul &&
             v9x_fw.signature_bytes != 0ul &&
             (v9x_fw.signature_bytes & 3ul) == 0ul &&
             v9x_fw.signature_bytes <= 0x1000ul &&
             v9x_inside(v9x_fw.signatures,
                        v9x_fw.signature_bytes * v9x_fw.signature_count,
                        v9x_fw.bytes) &&
             v9x_inside(v9x_fw.signature_at, v9x_fw.signature_bytes,
                        v9x_fw.image_bytes), "signatures");
    meta = v9x_at(header + 16ul);
    v9x_fw.fuse_version = v9x_at(meta);
    v9x_fw.engine = v9x_at(meta + 4ul);
    v9x_fw.ucode = v9x_at(meta + 8ul);
    load = v9x_at(header + 28ul);
    v9x_fw.data = v9x_at(load + 8ul);
    v9x_fw.data_bytes = v9x_at(load + 12ul);
    v9x_fw.code = v9x_at(load + 20ul);
    v9x_fw.code_bytes = v9x_at(load + 24ul);
    v9x_need(v9x_fw.code_bytes != 0ul && v9x_fw.data_bytes != 0ul &&
             ((v9x_fw.code | v9x_fw.code_bytes | v9x_fw.data |
               v9x_fw.data_bytes) & (V9X_DMA_BYTES - 1ul)) == 0ul &&
             v9x_inside(v9x_fw.code, v9x_fw.code_bytes,
                        v9x_fw.image_bytes) &&
             v9x_inside(v9x_fw.data, v9x_fw.data_bytes,
                        v9x_fw.image_bytes) &&
             v9x_fw.signature_at >= v9x_fw.data, "code or data");

    v9x_number("File", "Signatures", v9x_fw.signature_count);
    v9x_number("File", "SignatureBytes", v9x_fw.signature_bytes);
    v9x_key("File", "SignatureAt", v9x_fw.signature_at);
    v9x_key("File", "Code", v9x_fw.code);
    v9x_key("File", "CodeBytes", v9x_fw.code_bytes);
    v9x_key("File", "Data", v9x_fw.data);
    v9x_key("File", "DataBytes", v9x_fw.data_bytes);
    v9x_number("File", "FuseVersion", v9x_fw.fuse_version);
    v9x_key("File", "Engine", v9x_fw.engine);
    v9x_number("File", "Ucode", v9x_fw.ucode);
    v9x_need(v9x_fw.engine == V9X_FW_ENGINE && v9x_fw.ucode == V9X_FW_UCODE,
             "not the scrubber");
}

/* The signature for the card's fuse version, copied into the image, as
 * ga100_flcn_fw_signature chooses it: the card's version is the number of
 * its highest set bit, and the signatures run from the file's version down.
 */
static void v9x_sign(DWORD fuse)
{
    DWORD version = 0ul;
    DWORD chosen;
    DWORD index;

    while (fuse != 0ul) {
        ++version;
        fuse >>= 1;
    }
    v9x_number("Scrub", "CardFuseVersion", version);
    if (version == 0ul) {
        chosen = v9x_fw.signature_count - 1ul;
    } else {
        if (v9x_fw.fuse_version < version) {
            v9x_end("FILE-TOO-OLD-FOR-CARD", 6u);
        }
        chosen = v9x_fw.fuse_version - version;
    }
    if (chosen >= v9x_fw.signature_count) {
        v9x_end("NO-SIGNATURE-FOR-CARD", 6u);
    }
    v9x_number("Scrub", "SignatureChosen", chosen);
    for (index = 0ul; index < v9x_fw.signature_bytes / 4ul; ++index) {
        v9x_file[(v9x_fw.image + v9x_fw.signature_at) / 4ul + index] =
            v9x_file[(v9x_fw.signatures +
                      chosen * v9x_fw.signature_bytes) / 4ul + index];
    }
}

/* ---- The card. ---- */

static const struct {
    DWORD offset;
    const char *name;
} v9x_state[] = {
    { 0x000000ul, "Boot0" },
    { 0x000200ul, "PmcEnable" },
    { V9X_PMC_ENGINES, "PmcEngines" },
    { 0x118128ul, "BiosDone" },
    { 0x118234ul, "BiosStage" },
    { 0x1183a4ul, "MemoryMib" },
    { V9X_MEM_LOCK, "MemoryLock" },
    { 0x1fa81cul, "Range1Low" },
    { 0x1fa820ul, "Range1High" },
    { 0x1fa824ul, "Range2Low" },
    { 0x1fa828ul, "Range2High" },
    { 0x1fa82cul, "Range82C" },
    { 0x1fa830ul, "Range830" },
    { 0x824100ul, "FuseNvdec1" },
    { 0x824134ul, "FuseNvdec14" },
    { 0x824140ul, "FuseSec2_1" },
    { 0x8241c0ul, "FuseGsp1" },
    { 0x110040ul, "GspMailbox0" },
    { 0x1100f4ul, "GspHwcfg2" },
    { 0x110100ul, "GspCpuctl" },
    { 0x110108ul, "GspHwcfg" },
    { 0x110240ul, "GspSctl" },
    { 0x111388ul, "GspRiscv" },
    { 0x111668ul, "GspSelect" },
    { 0x840040ul, "Sec2Mailbox0" },
    { 0x8400f4ul, "Sec2Hwcfg2" },
    { 0x840100ul, "Sec2Cpuctl" },
    { 0x840108ul, "Sec2Hwcfg" },
    { 0x840240ul, "Sec2Sctl" },
    { 0x841388ul, "Sec2Riscv" },
    { 0x841668ul, "Sec2Select" },
    { 0x409100ul, "FecsCpuctl" },
    { 0x409108ul, "FecsHwcfg" },
    { 0x41a100ul, "GpccsCpuctl" },
    { V9X_NVDEC + V9X_FL_MAILBOX0, "NvdecMailbox0" },
    { V9X_NVDEC + V9X_FL_MAILBOX1, "NvdecMailbox1" },
    { V9X_NVDEC + V9X_FL_ITFEN, "NvdecItfen" },
    { V9X_NVDEC + V9X_FL_HWCFG2, "NvdecHwcfg2" },
    { V9X_NVDEC + V9X_FL_CPUCTL, "NvdecCpuctl" },
    { V9X_NVDEC + V9X_FL_HWCFG, "NvdecHwcfg" },
    { V9X_NVDEC + V9X_FL_DMACTL, "NvdecDmactl" },
    { V9X_NVDEC + V9X_FL_DMA_COMMAND, "NvdecDmaCommand" },
    { V9X_NVDEC + V9X_FL_SCTL, "NvdecSctl" },
    { V9X_NVDEC + V9X_FL_TARGET, "NvdecTarget" },
    { V9X_NVDEC + V9X_FL_624, "Nvdec624" },
    { V9X_NVDEC_2 + V9X_F2_ALGORITHM, "NvdecAlgorithm" },
    { V9X_NVDEC_2 + V9X_F2_SIGNATURE, "NvdecSignature" }
};

#define V9X_STATE_COUNT (sizeof(v9x_state) / sizeof(v9x_state[0]))

static void v9x_report_state(const char *section)
{
    DWORD index;

    v9x_begin();
    for (index = 0ul; index < V9X_STATE_COUNT; ++index) {
        v9x_read(v9x_state[index].offset);
    }
    v9x_run(section);
    for (index = 0ul; index < V9X_STATE_COUNT; ++index) {
        v9x_key(section, v9x_state[index].name, v9x_value(index));
    }
}

static DWORD v9x_read_now(const char *stage, DWORD offset)
{
    v9x_begin();
    v9x_read(offset);
    v9x_run(stage);
    return v9x_value(0ul);
}

/* A register's bits under mask set to value, in two runs. */
static void v9x_change(const char *stage, DWORD offset, DWORD mask,
                       DWORD value)
{
    DWORD now = v9x_read_now(stage, offset);

    v9x_begin();
    v9x_write(offset, (now & ~mask) | value);
    v9x_run(stage);
}

/* nvkm_falcon_reset for NVDEC: interfaces and interrupts off, the engine's
 * reset bit, its memories cleared by the hardware, the chip's identity. */
static void v9x_reset(void)
{
    DWORD boot0;
    DWORD waited;

    v9x_change("ResetOff", V9X_NVDEC + V9X_FL_ITFEN, 0x3ul, 0ul);
    boot0 = v9x_read_now("ResetOff", 0ul);
    v9x_begin();
    v9x_write(V9X_NVDEC + V9X_FL_IRQMCLR, 0xfffffffful);
    v9x_read(V9X_NVDEC + V9X_FL_HWCFG2);
    v9x_op(V9X_OP_DELAY, 1000ul, 0ul, 0ul);
    v9x_op(V9X_OP_RESET, 0ul, 0ul, 0ul);
    v9x_op(V9X_OP_RESET, 1ul, 0ul, 0ul);
    waited = v9x_wait(V9X_NVDEC + V9X_FL_HWCFG2, V9X_FL_MEM_CLEARING, 0ul);
    v9x_write(V9X_NVDEC + V9X_FL_IDENTITY, boot0);
    v9x_run("Reset");
    v9x_number("Scrub", "ResetWait", v9x_value(waited));
    if (v9x_value(waited) == V9X_OP_TIMEOUT) {
        v9x_report_state("AfterFailure");
        v9x_end("RESET-TIMEOUT", 7u);
    }
}

/* One memory's worth of 256-byte transfers. The source register holds the
 * buffer plus base; each transfer names its offset from there. */
static void v9x_transfer(const char *stage, DWORD base, DWORD first,
                         DWORD bytes, DWORD command)
{
    DWORD at;
    DWORD waits[V9X_FW_FILE_MAX / V9X_DMA_BYTES];
    DWORD count = 0ul;
    DWORD index;

    v9x_begin();
    v9x_op(V9X_OP_SOURCE, 0ul, base, 0ul);
    v9x_write(V9X_NVDEC + V9X_FL_DMA_HIGH, 0ul);
    for (at = 0ul; at < bytes; at += V9X_DMA_BYTES) {
        v9x_write(V9X_NVDEC + V9X_FL_DMA_DEST, at);
        v9x_write(V9X_NVDEC + V9X_FL_DMA_OFFSET, first + at);
        v9x_write(V9X_NVDEC + V9X_FL_DMA_COMMAND, command);
        waits[count++] = v9x_wait(V9X_NVDEC + V9X_FL_DMA_COMMAND,
                                  V9X_FL_DMA_IDLE, V9X_FL_DMA_IDLE);
    }
    v9x_run(stage);
    for (index = 0ul; index < count; ++index) {
        if (v9x_value(waits[index]) == V9X_OP_TIMEOUT) {
            v9x_number("Scrub", "TransferStuck", index);
            v9x_report_state("AfterFailure");
            v9x_end("TRANSFER-TIMEOUT", 8u);
        }
    }
    v9x_number("Scrub", stage, count);
}

static void v9x_scrub(void)
{
    DWORD fuse;
    DWORD words = v9x_fw.image_bytes / 4ul;
    DWORD index;
    DWORD wait_1;
    DWORD wait_2;
    DWORD mailbox;
    DWORD control;
    DWORD lock;

    lock = v9x_read_now("Precheck", V9X_MEM_LOCK);
    if ((lock & V9X_MEM_LOCKED) == 0ul) {
        v9x_end("NOT-LOCKED", 0u);
    }
    /* Read, not assumed: the processor answers and is not running. */
    control = v9x_read_now("Precheck", V9X_NVDEC + V9X_FL_CPUCTL);
    v9x_key("Scrub", "CpuctlBefore", control);
    if ((control & 0xffff0000ul) == 0xbadf0000ul) {
        v9x_end("PROCESSOR-NOT-READABLE", 7u);
    }
    fuse = v9x_read_now("Precheck", V9X_FW_FUSES + (v9x_fw.ucode - 1ul) * 4ul);
    v9x_key("Scrub", "Fuse", fuse);
    if ((fuse & 0xffff0000ul) == 0xbadf0000ul) {
        v9x_end("FUSE-NOT-READABLE", 7u);
    }
    v9x_sign(fuse);

    v9x_begin();
    v9x_vram_data(0ul, v9x_file + v9x_fw.image / 4ul, words);
    v9x_op(V9X_OP_VRAM_BLOCK, 0ul, words, 0ul);
    v9x_run("Buffer");
    v9x_key("Scrub", "BufferPhysical", v9x_result.buffer_phys);
    for (index = 0ul; index < words; ++index) {
        if (v9x_result.block[index] !=
            v9x_file[v9x_fw.image / 4ul + index]) {
            v9x_end("BUFFER-WRONG", 7u);
        }
    }

    v9x_reset();
    v9x_change("Target", V9X_NVDEC + V9X_FL_624, 0x80ul, 0x80ul);
    v9x_begin();
    v9x_write(V9X_NVDEC + V9X_FL_DMACTL, 0ul);
    v9x_run("Target");
    v9x_change("Target", V9X_NVDEC + V9X_FL_TARGET, V9X_TARGET_MASK,
               V9X_TARGET_SYSTEM);
    v9x_transfer("CodeBlocks", 0ul, v9x_fw.code, v9x_fw.code_bytes,
                 V9X_DMA_CODE);
    v9x_transfer("DataBlocks", v9x_fw.data, 0ul, v9x_fw.data_bytes,
                 V9X_DMA_DATA);
    v9x_report_state("Loaded");

    v9x_begin();
    v9x_write(V9X_NVDEC_2 + V9X_F2_SIGNATURE,
              v9x_fw.signature_at - v9x_fw.data);
    v9x_write(V9X_NVDEC_2 + V9X_F2_ENGINE, v9x_fw.engine);
    v9x_write(V9X_NVDEC_2 + V9X_F2_UCODE, v9x_fw.ucode);
    v9x_write(V9X_NVDEC_2 + V9X_F2_ALGORITHM, 1ul);
    /* Not 0, which is the file's word for success. */
    v9x_write(V9X_NVDEC + V9X_FL_MAILBOX0, 0xcafebeeful);
    v9x_write(V9X_NVDEC + V9X_FL_BOOTVEC, v9x_fw.code);
    v9x_write(V9X_NVDEC + V9X_FL_CPUCTL, V9X_FL_START);
    wait_1 = v9x_wait(V9X_NVDEC + V9X_FL_CPUCTL, V9X_FL_HALTED,
                      V9X_FL_HALTED);
    wait_2 = v9x_wait(V9X_NVDEC + V9X_FL_CPUCTL, V9X_FL_HALTED,
                      V9X_FL_HALTED);
    v9x_run("Start");
    v9x_number("Scrub", "HaltWait1", v9x_value(wait_1));
    v9x_number("Scrub", "HaltWait2", v9x_value(wait_2));
    v9x_report_state("After");
    mailbox = v9x_read_now("Verdict", V9X_NVDEC + V9X_FL_MAILBOX0);
    lock = v9x_read_now("Verdict", V9X_MEM_LOCK);
    v9x_key("Scrub", "Mailbox0", mailbox);
    v9x_key("Scrub", "LockAfter", lock);
    if (v9x_value(0ul) != lock || mailbox == 0xcafebeeful) {
        v9x_end("DID-NOT-RUN", 10u);
    }
    if (mailbox != 0ul) {
        v9x_end("FILE-REPORTED-ERROR", 10u);
    }
    v9x_end((lock & V9X_MEM_LOCKED) == 0ul ? "UNLOCKED" : "RAN-STILL-LOCKED",
            (lock & V9X_MEM_LOCKED) == 0ul ? 0u : 10u);
}

void __stdcall V9xGa102FirmwareEntry(void)
{
    int scrub = v9x_switch_given("/scrub");

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_GAFW_PATH);
    DeleteFileA(V9X_GAFW_LOG);
    v9x_text("Report", "Tool", "V9XGAFW");
    v9x_text("Report", "Build", V9X_BUILD_ID);
    if (v9x_switch_given("/parse")) {
        v9x_load_file();
        v9x_end("PARSED", 0u);
    }
    if (v9x_switch_given("/load")) {
        v9x_device = CreateFileA(V9X_GAFW_VXD, 0, 0, 0, CREATE_NEW,
                                 FILE_FLAG_DELETE_ON_CLOSE, 0);
        if (v9x_device == INVALID_HANDLE_VALUE) {
            v9x_key("Report", "LoadError", GetLastError());
            v9x_end("VXD-LOAD-FAILED", 2u);
        }
        v9x_begin();
        v9x_run("Load");
        v9x_end("LOADED", 0u);
    }
    if (!scrub && !v9x_switch_given("/state")) {
        v9x_end("NOTHING-ASKED", 0u);
    }
    if (scrub) {
        /* A bad file ends the run before the card is touched. */
        v9x_load_file();
    }
    v9x_open();
    v9x_report_state("Before");
    if (scrub) {
        v9x_scrub();
    }
    v9x_end("STATE-READ", 0u);
}
