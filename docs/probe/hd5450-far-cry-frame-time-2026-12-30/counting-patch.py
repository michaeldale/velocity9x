"""Throwaway: where the Evergreen path's waits and copies go. Totals in
C:\\V9XDIAG\\FCD.TXT, rewritten each 100 turns of the arena. Undo with
git checkout of the two files."""
root = 'C:/everything/velocity9x-wt/hd5450/src/display32/'

def patch(name, pairs):
    raw = open(root + name, 'rb').read().decode('utf-8')
    nl = '\r\n' if '\r\n' in raw else '\n'
    t = raw.replace('\r\n', '\n')
    for old, new in pairs:
        assert t.count(old) == 1, (name, t.count(old), old[:70])
        t = t.replace(old, new)
    open(root + name, 'wb').write(t.replace('\n', nl).encode('utf-8'))

patch('engines/eg_cp.c', [
    ('static void v9x_eg_cp_log_text(HANDLE file, const char *text)\n{',
     '''/* FCDBG */
DWORD v9x_fcd[32];
static DWORD v9x_fcd_low[32];
static DWORD v9x_fcd_last;
static DWORD v9x_fcd_reason = 8ul;

static void v9x_fcd_time(DWORD slot, DWORD started)
{
    v9x_fcd_low[slot] += v9x_rdtsc_low() - started;
    v9x_fcd[slot] += v9x_fcd_low[slot] >> 10;
    v9x_fcd_low[slot] &= 1023ul;
}

static void v9x_eg_cp_log_text(HANDLE file, const char *text)
{'''),
    ('/* The registers and the submission log, once, at the first quarantine. */',
     '''static void v9x_fcd_write(void)
{
    HANDLE file = v9x_debug_file("C:\\\\V9XDIAG\\\\FCD.TXT", FILE_SHARE_READ,
                                 CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL);
    DWORD pair[2];
    DWORD index;

    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    v9x_rdtsc_pair(pair);
    v9x_eg_cp_log_hex(file, "tsclo=", pair[0]);
    v9x_eg_cp_log_hex(file, "tschi=", pair[1]);
    for (index = 0ul; index < 32ul; ++index) {
        v9x_eg_cp_log_hex(file, "v=", v9x_fcd[index]);
    }
    (void)CloseHandle(file);
}

/* The registers and the submission log, once, at the first quarantine. */'''),
    ('    for (spins = 0ul; spins < V9X_EG_CP_SPINS; ++spins) {\n'
     '        if (V9X_EG_CP_RING_DWORDS - 1ul - v9x_eg_cp_pending() >= needed) {\n'
     '            break;\n        }\n    }\n',
     '''    {
        DWORD fcd_at = v9x_rdtsc_low();

        ++v9x_fcd[0];
        v9x_fcd[1] += count;
        /* The card idle as work is brought: since the last at the most. */
        if (v9x_eg_cp_pending() == 0ul &&
            (v9x_eg_cp_read32(V9X_EG_GRBM_STATUS) & V9X_EG_GUI_ACTIVE) ==
                0ul) {
            ++v9x_fcd[16];
            v9x_fcd_time(17ul, v9x_fcd_last);
        }
        v9x_fcd_time(18ul, fcd_at);
        fcd_at = v9x_rdtsc_low();
    for (spins = 0ul; spins < V9X_EG_CP_SPINS; ++spins) {
        if (V9X_EG_CP_RING_DWORDS - 1ul - v9x_eg_cp_pending() >= needed) {
            break;
        }
    }
        if (spins != 0ul) {
            ++v9x_fcd[2];
            v9x_fcd_time(3ul, fcd_at);
        } else {
            v9x_fcd_time(19ul, fcd_at);
        }
    }
'''),
    ('    v9x_eg_cp_kick();\n    return 1;\n}\n\n/* All of it read',
     '    v9x_eg_cp_kick();\n    v9x_fcd_last = v9x_rdtsc_low();\n'
     '    return 1;\n}\n\n/* All of it read'),
    ('''    if (!v9x_eg_cp_poll_idle(wait ? V9X_EG_CP_SPINS
                                  : V9X_EG_CP_QUICK_READS)) {
        if (wait) {''',
     '''    {
        DWORD fcd_at = v9x_rdtsc_low();
        int fcd_idle = v9x_eg_cp_poll_idle(wait ? V9X_EG_CP_SPINS
                                                : V9X_EG_CP_QUICK_READS);

        ++v9x_fcd[v9x_fcd_reason];
        v9x_fcd_time(v9x_fcd_reason + 1ul, fcd_at);
        v9x_fcd_last = v9x_rdtsc_low();
    if (!fcd_idle) {
        if (wait) {'''),
    ('        return 0;\n    }\n'
     '    v9x_eg_cp_write32(V9X_EG_HDP_MEM_COHERENCY_FLUSH, 1ul);\n'
     '    v9x_eg_cp_dirty = 0;\n',
     '        return 0;\n    }\n    }\n'
     '    v9x_eg_cp_write32(V9X_EG_HDP_MEM_COHERENCY_FLUSH, 1ul);\n'
     '    v9x_eg_cp_dirty = 0;\n'),
    ('        if (!v9x_eg_cp_drain(1)) {\n            return 0;\n        }\n'
     '        v9x_eg_cp_vertex_at = 0ul;\n',
     '        v9x_fcd_reason = 4ul;\n'
     '        if (!v9x_eg_cp_drain(1)) {\n            return 0;\n        }\n'
     '        v9x_fcd_reason = 8ul;\n'
     '        if ((v9x_fcd[4] % 100ul) == 0ul) {\n'
     '            v9x_fcd_write();\n        }\n'
     '        v9x_eg_cp_vertex_at = 0ul;\n'),
    ('    v9x_eg_cp_vertex_at += rounded;\n',
     '    v9x_eg_cp_vertex_at += rounded;\n    v9x_fcd[10] += rounded;\n'),
])
patch('d3d/d3d_eg.c', [
    ('static int v9x_d3d_eg_draw_shader9_vs(const V9X_R3D_DRAW *draw,',
     '''/* FCDBG */
extern DWORD v9x_fcd[32];
static const void *v9x_fcd_from[1024];
static DWORD v9x_fcd_bytes[1024];
static int v9x_d3d_eg_draw_shader9_vs(const V9X_R3D_DRAW *draw,'''),
    ('    v9x_d3d_eg_arena_put(linear, run.table, table_bytes);\n'
     '    v9x_d3d_eg_arena_put(linear + vs_at / 4ul, v9x_d3d_eg_vs_table,\n',
     '    ++v9x_fcd[15];\n    v9x_fcd[11] += table_bytes;\n'
     '    v9x_fcd[12] += vs_bytes;\n    v9x_fcd[14] += vs->index_count * 2ul;\n'
     '    v9x_d3d_eg_arena_put(linear, run.table, table_bytes);\n'
     '    v9x_d3d_eg_arena_put(linear + vs_at / 4ul, v9x_d3d_eg_vs_table,\n'),
    ('        v9x_d3d_eg_arena_put(linear + at[n] / 4ul, vs->stream_data[n],\n',
     '''        {
            DWORD k = ((DWORD)vs->stream_data[n] >> 4) & 1023ul;

            v9x_fcd[13] += vs->stream_bytes[n];
            if (v9x_fcd_from[k] == vs->stream_data[n] &&
                v9x_fcd_bytes[k] == vs->stream_bytes[n]) {
                v9x_fcd[20] += vs->stream_bytes[n];
            }
            v9x_fcd_from[k] = vs->stream_data[n];
            v9x_fcd_bytes[k] = vs->stream_bytes[n];
        }
        v9x_d3d_eg_arena_put(linear + at[n] / 4ul, vs->stream_data[n],
'''),
])
