/*
 * V9XRNHD.EXE: read-only sampling of an AMD Renoir/Cezanne HD Audio
 * controller's stream DMA (1002:1637).
 *
 * GitHub 38 / WDMHDA#104, docs\plans\display-audio-hdmi-dp.md Phase 6. With
 * the DP audio packets turned on, M-VEYK4N's monitor plays a hum that
 * stops seconds into a longer piece of music
 * (docs\decisions\2026-12-02-cezanne-dp-audio-enabled.md). This shows
 * what the audio driver's DMA does meanwhile: 24 samples 250 ms apart of
 * the wall clock, the interrupt status and every stream descriptor's
 * control/status word and link position (LPIB), then the running output
 * stream's buffer descriptor list. Writes C:\V9XDIAG\V9XRNHD.INI:
 *
 *   [Report]   build, device, BAR0, the VxD's status, GCAP's stream counts;
 *   [Regs]     registers 000h-27Fh from the first sample;
 *   [Samples]  T<i>=WALCLK INTSTS, then S<n>=CTLSTS,LPIB for every stream
 *              whose control word is not zero;
 *   [Bdl]      the first output stream with RUN set: CBL, LVI, FMT, BDPL,
 *              and its first 128 entries as address, length, IOC;
 *   [Buffer]   if those entries are one contiguous run, per later sample
 *              B<i>=peak changed-1KiB-blocks checksum of the cyclic
 *              buffer, and raw copies at samples 4, 12 and 20 in
 *              C:\V9XDIAG\RNHDBUF<i>.RAW (48 kHz 16-bit stereo here).
 *
 * RNHD.VXD reads only (hda_dma_probe.asm). Register layout: High
 * Definition Audio Specification 1.0a, section 3.3.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_RNHD_PATH        V9X_DIAG_PATH("V9XRNHD.INI")
#define V9X_RNHD_VXD         "\\\\.\\RNHD.VXD"
#define V9X_RNHD_MAGIC       0x44484e52ul
#define V9X_RNHD_READ        1u
#define V9X_RNHD_HEADER      8u
#define V9X_REG_DWORDS       0xa0u
#define V9X_BDL_DWORDS       512u
#define V9X_BDL_ENTRIES      128u
#define V9X_NO_STREAM        0xfffffffful
#define V9X_SAMPLES          24u
#define V9X_SAMPLE_MS        250u
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE       0x80000000ul
#define V9X_PCI_BUSES        16ul
#define V9X_PCI_DEVICES      32ul
#define V9X_PCI_FUNCTIONS    8ul
#define V9X_VENDOR_ATI       0x1002ul
#define V9X_DEVICE_AUDIO     0x1637ul
#define V9X_DEVICE_AUDIO_EG  0xaa68ul

#define V9X_ST_REGS_READ     0x00000008ul
#define V9X_ST_BDL_READ      0x00000040ul
#define V9X_ST_BUF_READ      0x00000100ul

/* The cyclic buffer copy: up to 128 KiB, compared in 1 KiB blocks
 * between samples; raw copies saved at three samples. */
#define V9X_BUF_BYTES        0x00020000ul
#define V9X_BUF_DWORDS       (V9X_BUF_BYTES / 4ul)
#define V9X_BLOCK_DWORDS     256ul
#define V9X_BLOCKS           (V9X_BUF_DWORDS / V9X_BLOCK_DWORDS)

/* HD Audio 1.0a section 3.3: GCAP 00h (ISS 11:8, OSS 15:12), INTSTS 24h,
 * WALCLK 30h; stream descriptors from 80h, 20h each: CTL 23:0 and STS
 * 31:24 at 00h (RUN is CTL bit 1), LPIB 04h, CBL 08h, LVI 0Ch (16 bits),
 * FMT 12h (16 bits), BDPL 18h. BDL entries: address low, address high,
 * length, IOC in bit 0 of the last dword (3.6.2). */
#define V9X_HDA_GCAP         0x00u
#define V9X_HDA_INTSTS       0x24u
#define V9X_HDA_WALCLK       0x30u
#define V9X_HDA_SD_FIRST     0x80u
#define V9X_HDA_SD_STRIDE    0x20u
#define V9X_HDA_SD_COUNT     16u
#define V9X_HDA_SD_CTLSTS    0x00u
#define V9X_HDA_SD_LPIB      0x04u
#define V9X_HDA_SD_CBL       0x08u
#define V9X_HDA_SD_LVI       0x0cu
#define V9X_HDA_SD_FMT       0x10u
#define V9X_HDA_SD_BDPL      0x18u
#define V9X_HDA_SD_RUN       0x00000002ul

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

struct v9x_rnhd_request {
    DWORD config;
    DWORD stream;
    DWORD buffer;
};

struct v9x_rnhd_result {
    DWORD magic;
    DWORD status;
    DWORD id;
    DWORD bar0;
    DWORD bar0_high;
    DWORD cf8;
    DWORD bdpl;
    DWORD reserved;
    DWORD regs[V9X_REG_DWORDS];
    DWORD bdl[V9X_BDL_DWORDS];
    DWORD buf[V9X_BUF_DWORDS];
};

typedef char v9x_rnhd_header_matches[
    offsetof(struct v9x_rnhd_result, regs) ==
    sizeof(DWORD) * V9X_RNHD_HEADER ? 1 : -1];

static struct v9x_rnhd_request v9x_request;
static struct v9x_rnhd_result v9x_result;
static DWORD v9x_block_sums[V9X_BLOCKS];

static DWORD v9x_config_read(DWORD device, DWORD offset)
{
    DWORD saved;
    DWORD value;

    saved = v9x_inpd(V9X_PCI_ADDRESS);
    v9x_outpd(V9X_PCI_ADDRESS, device | (offset & 0xfcul));
    value = v9x_inpd(V9X_PCI_DATA);
    v9x_outpd(V9X_PCI_ADDRESS, saved);
    return value;
}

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
    int count;
    int at;

    count = 0;
    do {
        digits[count++] = (char)('0' + (int)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul);
    at = 0;
    while (count != 0) {
        text[at++] = digits[--count];
    }
    text[at] = '\0';
}

static void v9x_text(const char *section, const char *key, const char *value)
{
    WritePrivateProfileStringA(section, key, value, V9X_RNHD_PATH);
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

static void v9x_finish(UINT code)
{
    WritePrivateProfileStringA(0, 0, 0, V9X_RNHD_PATH);
    ExitProcess(code);
}

static DWORD v9x_reg(DWORD offset)
{
    return v9x_result.regs[offset >> 2];
}

/* The first 1002:1637 or 1002:AA68 (the HD 5450's HDMI audio) on buses
 * 0-15, any function; 0 if none. On M-VEYK4N it is 04:00.1. */
static DWORD v9x_find_audio(void)
{
    DWORD bus;
    DWORD slot;
    DWORD function;
    DWORD config;
    DWORD id;

    for (bus = 0ul; bus < V9X_PCI_BUSES; ++bus) {
        for (slot = 0ul; slot < V9X_PCI_DEVICES; ++slot) {
            for (function = 0ul; function < V9X_PCI_FUNCTIONS; ++function) {
                config = V9X_PCI_ENABLE | (bus << 16) | (slot << 11) |
                         (function << 8);
                id = v9x_config_read(config, 0ul);
                if ((id & 0xfffful) == V9X_VENDOR_ATI &&
                    ((id >> 16) == V9X_DEVICE_AUDIO ||
                     (id >> 16) == V9X_DEVICE_AUDIO_EG)) {
                    return config;
                }
            }
        }
    }
    return 0ul;
}

/* One DIOC read. Returns nonzero if the registers were read. */
static int v9x_read(HANDLE device, DWORD stream, DWORD buffer)
{
    DWORD returned;
    BOOL ok;

    v9x_request.stream = stream;
    v9x_request.buffer = buffer;
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_RNHD_READ, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_RNHD_MAGIC) {
        return 0;
    }
    return (v9x_result.status & V9X_ST_REGS_READ) != 0ul;
}

/* T<i>=WALCLK INTSTS S<n>=CTLSTS,LPIB ... for streams in use. */
static void v9x_sample_line(DWORD sample)
{
    char key[8];
    char line[400];
    DWORD stream;
    DWORD base;
    DWORD control;
    int at;

    lstrcpyA(key, "T");
    v9x_decimal(key + 1, sample);
    v9x_hex(line, v9x_reg(V9X_HDA_WALCLK), 8);
    line[8] = ' ';
    v9x_hex(line + 9, v9x_reg(V9X_HDA_INTSTS), 8);
    at = 17;
    for (stream = 0ul; stream < V9X_HDA_SD_COUNT; ++stream) {
        base = V9X_HDA_SD_FIRST + stream * V9X_HDA_SD_STRIDE;
        control = v9x_reg(base + V9X_HDA_SD_CTLSTS);
        if ((control & 0x00fffffful) == 0ul) {
            continue;
        }
        line[at++] = ' ';
        line[at++] = 'S';
        v9x_decimal(line + at, stream);
        at = lstrlenA(line);
        line[at++] = '=';
        v9x_hex(line + at, control, 8);
        at += 8;
        line[at++] = ',';
        v9x_hex(line + at, v9x_reg(base + V9X_HDA_SD_LPIB), 8);
        at += 8;
        line[at] = '\0';
    }
    v9x_text("Samples", key, line);
}

/* Nonzero if the first BDL entries are one physically contiguous run,
 * so the buffer copy from entry 0's address is the stream's buffer. */
static int v9x_bdl_contiguous(DWORD stream)
{
    DWORD base;
    DWORD last;
    DWORD entry;
    DWORD expect;

    base = V9X_HDA_SD_FIRST + stream * V9X_HDA_SD_STRIDE;
    last = v9x_reg(base + V9X_HDA_SD_LVI) & 0xfful;
    if (last >= V9X_BDL_ENTRIES) {
        return 0;
    }
    expect = v9x_result.bdl[0];
    for (entry = 0ul; entry <= last; ++entry) {
        if (v9x_result.bdl[entry * 4ul + 1ul] != 0ul ||
            v9x_result.bdl[entry * 4ul] != expect) {
            return 0;
        }
        expect += v9x_result.bdl[entry * 4ul + 2ul];
    }
    return 1;
}

/* B<i>=peak changed-blocks sum: the largest 16-bit sample magnitude in
 * the buffer, how many 1 KiB blocks differ from the previous sample, and
 * a running sum of the buffer's dwords. */
static void v9x_buffer_line(DWORD sample, DWORD bytes)
{
    char key[8];
    char line[48];
    DWORD dwords;
    DWORD index;
    DWORD block;
    DWORD sum;
    DWORD total;
    DWORD changed;
    DWORD peak;
    long value;

    dwords = bytes / 4ul;
    if (dwords > V9X_BUF_DWORDS) {
        dwords = V9X_BUF_DWORDS;
    }
    peak = 0ul;
    total = 0ul;
    changed = 0ul;
    for (block = 0ul; block * V9X_BLOCK_DWORDS < dwords; ++block) {
        sum = 0ul;
        for (index = block * V9X_BLOCK_DWORDS;
             index < (block + 1ul) * V9X_BLOCK_DWORDS && index < dwords;
             ++index) {
            sum = (sum << 1 | sum >> 31) ^ v9x_result.buf[index];
            value = (long)(short)(v9x_result.buf[index] & 0xfffful);
            if (value < 0) {
                value = -value;
            }
            if ((DWORD)value > peak) {
                peak = (DWORD)value;
            }
            value = (long)(short)(v9x_result.buf[index] >> 16);
            if (value < 0) {
                value = -value;
            }
            if ((DWORD)value > peak) {
                peak = (DWORD)value;
            }
        }
        if (sample != 0ul && sum != v9x_block_sums[block]) {
            ++changed;
        }
        v9x_block_sums[block] = sum;
        total += sum;
    }
    lstrcpyA(key, "B");
    v9x_decimal(key + 1, sample);
    v9x_decimal(line, peak);
    lstrcatA(line, " ");
    v9x_decimal(line + lstrlenA(line), changed);
    lstrcatA(line, " ");
    v9x_hex(line + lstrlenA(line), total, 8);
    v9x_text("Buffer", key, line);
}

/* Saves the buffer copy as C:\V9XDIAG\RNHDBUF<n>.RAW. */
static void v9x_save_buffer(DWORD number, DWORD bytes)
{
    char path[64];
    HANDLE file;
    DWORD written;

    lstrcpyA(path, V9X_DIAG_PATH("RNHDBUF"));
    v9x_decimal(path + lstrlenA(path), number);
    lstrcatA(path, ".RAW");
    if (bytes > V9X_BUF_BYTES) {
        bytes = V9X_BUF_BYTES;
    }
    file = CreateFileA(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    WriteFile(file, v9x_result.buf, bytes, &written, 0);
    CloseHandle(file);
}

static void v9x_publish_regs(void)
{
    char key[8];
    DWORD index;

    for (index = 0ul; index < V9X_REG_DWORDS; ++index) {
        lstrcpyA(key, "R");
        v9x_hex(key + 1, index * 4ul, 3);
        v9x_key("Regs", key, v9x_result.regs[index]);
    }
}

static void v9x_publish_bdl(DWORD stream)
{
    char key[8];
    char text[40];
    DWORD base;
    DWORD entry;
    DWORD last;

    base = V9X_HDA_SD_FIRST + stream * V9X_HDA_SD_STRIDE;
    v9x_number("Bdl", "Stream", stream);
    v9x_key("Bdl", "CtlSts", v9x_reg(base + V9X_HDA_SD_CTLSTS));
    v9x_key("Bdl", "Cbl", v9x_reg(base + V9X_HDA_SD_CBL));
    v9x_key("Bdl", "Lvi", v9x_reg(base + V9X_HDA_SD_LVI) & 0xfffful);
    v9x_key("Bdl", "Fmt", v9x_reg(base + V9X_HDA_SD_FMT) >> 16);
    v9x_key("Bdl", "Bdpl", v9x_reg(base + V9X_HDA_SD_BDPL));
    if ((v9x_result.status & V9X_ST_BDL_READ) == 0ul) {
        v9x_text("Bdl", "Entries", "not-read");
        return;
    }
    last = v9x_reg(base + V9X_HDA_SD_LVI) & 0xfful;
    if (last >= V9X_BDL_ENTRIES) {
        last = V9X_BDL_ENTRIES - 1ul;
    }
    for (entry = 0ul; entry <= last; ++entry) {
        lstrcpyA(key, "E");
        v9x_decimal(key + 1, entry);
        v9x_hex(text, v9x_result.bdl[entry * 4ul + 1ul], 8);
        v9x_hex(text + 8, v9x_result.bdl[entry * 4ul], 8);
        text[16] = ' ';
        v9x_hex(text + 17, v9x_result.bdl[entry * 4ul + 2ul], 8);
        text[25] = ' ';
        v9x_hex(text + 26, v9x_result.bdl[entry * 4ul + 3ul], 8);
        v9x_text("Bdl", key, text);
    }
}

void __stdcall V9xHdaDmaEntry(void)
{
    HANDLE device;
    DWORD config;
    DWORD sample;
    DWORD gcap;
    DWORD inputs;
    DWORD outputs;
    DWORD stream;
    DWORD running;
    DWORD bytes;
    int contiguous;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_RNHD_PATH);
    v9x_text("Report", "Tool", "V9XRNHD");
    v9x_text("Report", "Build", V9X_BUILD_ID);
    v9x_text("Report", "Access", "mmio-read-only");

    config = v9x_find_audio();
    if (config == 0ul) {
        v9x_text("Report", "Result", "NO-AMD-HDMI-AUDIO");
        v9x_finish(1u);
    }
    v9x_key("Report", "Config", config);
    v9x_key("Report", "CommandStatus", v9x_config_read(config, 0x04ul));
    v9x_request.config = config;

    device = CreateFileA(V9X_RNHD_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text("Report", "Result", "VXD-LOAD-FAILED");
        v9x_key("Report", "LoadError", GetLastError());
        v9x_finish(2u);
    }

    running = V9X_NO_STREAM;
    contiguous = 0;
    for (sample = 0ul; sample < V9X_SAMPLES; ++sample) {
        if (!v9x_read(device, running, (DWORD)contiguous)) {
            v9x_key("Report", "Status", v9x_result.status);
            v9x_key("Report", "Bar0", v9x_result.bar0);
            v9x_text("Report", "Result", "READ-FAILED");
            CloseHandle(device);
            v9x_finish(3u);
        }
        v9x_sample_line(sample);
        if (contiguous && (v9x_result.status & V9X_ST_BUF_READ) != 0ul) {
            bytes = v9x_reg(V9X_HDA_SD_FIRST +
                            running * V9X_HDA_SD_STRIDE + V9X_HDA_SD_CBL);
            v9x_buffer_line(sample, bytes);
            if (sample == 4ul || sample == 12ul || sample == 20ul) {
                v9x_save_buffer(sample, bytes);
            }
        }
        if (sample == 0ul) {
            v9x_key("Report", "Status", v9x_result.status);
            v9x_key("Report", "Bar0", v9x_result.bar0);
            v9x_key("Report", "Bar0High", v9x_result.bar0_high);
            gcap = v9x_reg(V9X_HDA_GCAP);
            inputs = (gcap >> 8) & 0xful;
            outputs = (gcap >> 12) & 0xful;
            v9x_number("Report", "InputStreams", inputs);
            v9x_number("Report", "OutputStreams", outputs);
            v9x_publish_regs();
            for (stream = inputs; stream < inputs + outputs &&
                 stream < V9X_HDA_SD_COUNT; ++stream) {
                if ((v9x_reg(V9X_HDA_SD_FIRST + stream * V9X_HDA_SD_STRIDE) &
                     V9X_HDA_SD_RUN) != 0ul) {
                    running = stream;
                    break;
                }
            }
            if (running == V9X_NO_STREAM) {
                v9x_text("Bdl", "Stream", "none-running");
            } else if (v9x_read(device, running, 0ul)) {
                v9x_publish_bdl(running);
                contiguous = v9x_bdl_contiguous(running);
                v9x_text("Bdl", "Contiguous", contiguous ? "yes" : "no");
            }
        }
        Sleep(V9X_SAMPLE_MS);
    }
    CloseHandle(device);
    v9x_text("Report", "Result", "COMPLETE");
    v9x_finish(0u);
}
