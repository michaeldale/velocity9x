"""Throwaway: parts of the state filter off by C:\\V9XDIAG\\FCV.INI, [v] m=
  1 everything every time      2 resources and samplers not filtered
  4 the caches synced again after the registers
  8 CONTEXT_CONTROL, CTL_CONST, sampler 0, MODE_CONTROL every draw
 16 the SQ config registers every draw
 32 every register of the draw and the last one put, known or not
 64 a PS and VS partial flush before the registers
Undo with git checkout / the kept copies."""
root = 'C:/everything/velocity9x-wt/hd5450/'

def patch(name, pairs):
    raw = open(root + name, 'rb').read().decode('utf-8')
    nl = '\r\n' if '\r\n' in raw else '\n'
    t = raw.replace('\r\n', '\n')
    for old, new in pairs:
        assert t.count(old) == 1, (name, t.count(old), old[:70])
        t = t.replace(old, new)
    open(root + name, 'wb').write(t.replace('\n', nl).encode('utf-8'))

patch('src/chipsets/ati/evergreen/eg_3d.c', [
    ('void v9x_eg_pm4_shadow_forget(struct v9x_eg_pm4_shadow *shadow)\n',
     'v9x_u32 v9x_eg_fcv = 0ul;\n\n'
     'void v9x_eg_pm4_shadow_forget(struct v9x_eg_pm4_shadow *shadow)\n'),
    ('                if (shadow->have_stamp[reg] == shadow->epoch &&\n',
     '                if ((v9x_eg_fcv & 32ul) == 0ul &&\n'
     '                    shadow->have_stamp[reg] == shadow->epoch &&\n'),
    ('    if (same != 0ul) {\n        stream->count = at;',
     '    if (same != 0ul && (v9x_eg_fcv & 2ul) == 0ul) {\n        stream->count = at;'),
    ('''    if (stream->shadow != 0 && stream->shadow->known != 0ul) {
        v9x_eg_shadow_next(stream->shadow);
        return;
    }
''',
     '''    if (stream->shadow != 0 && stream->shadow->known != 0ul &&
        (v9x_eg_fcv & 1ul) == 0ul) {
        v9x_eg_shadow_next(stream->shadow);
        if ((v9x_eg_fcv & 64ul) != 0ul) {
            v9x_eg_pm4_put(stream, 0xc0004600ul);
            v9x_eg_pm4_put(stream, 0x0000040ful);
            v9x_eg_pm4_put(stream, 0xc0004600ul);
            v9x_eg_pm4_put(stream, 0x00000410ul);
        }
        if ((v9x_eg_fcv & 8ul) != 0ul) {
            v9x_eg_3d_default_state_tail(stream, v9x_eg_default_context, 0ul);
        }
        if ((v9x_eg_fcv & 16ul) == 0ul) {
            return;
        }
        sq[0] = EG_SQ_CONFIG_SET;
        sq[1] = EG_SQ_GPR_1_VALUE;
        sq[2] = EG_SQ_GPR_2_VALUE;
        sq[3] = EG_SQ_GPR_3_VALUE;
        sq[4] = 0ul;
        sq[5] = 0ul;
        sq[6] = EG_SQ_THREAD_VALUE;
        sq[7] = EG_SQ_THREAD_2_VALUE;
        sq[8] = EG_SQ_STACK_VALUE;
        sq[9] = EG_SQ_STACK_VALUE;
        sq[10] = EG_SQ_STACK_VALUE;
        v9x_eg_pm4_set_config1(stream, V9X_EG_SQ_DYN_GPR_FLUSH, 0ul);
        v9x_eg_pm4_set_config(stream, V9X_EG_SQ_CONFIG, sq, 11ul);
        return;
    }
'''),
    ('''    if (stream->shadow != 0) {
        v9x_eg_shadow_commit(stream);
    }
    v9x_eg_pm4_set_config1(stream, V9X_EG_VGT_PRIMITIVE_TYPE,
                           vertex->primitive);''',
     '''    if (stream->shadow != 0) {
        v9x_eg_shadow_commit(stream);
        if ((v9x_eg_fcv & 4ul) != 0ul) {
            v9x_eg_pm4_surface_sync(stream, V9X_EG_SYNC_SH_ACTION |
                                            V9X_EG_SYNC_TC_ACTION,
                                    EG_SYNC_ALL, 0ul, 0ul);
        }
    }
    v9x_eg_pm4_set_config1(stream, V9X_EG_VGT_PRIMITIVE_TYPE,
                           vertex->primitive);'''),
])
patch('src/display32/engines/eg_cp.c', [
    ('int v9x_eg_cp_drain(int wait)\n{\n',
     '''extern v9x_u32 v9x_eg_fcv;
static DWORD v9x_eg_fcv_calls;

int v9x_eg_cp_drain(int wait)
{
    if ((++v9x_eg_fcv_calls & 63ul) == 0ul) {
        HANDLE f = CreateFileA("C:\\\\V9XDIAG\\\\FCV.TXT", GENERIC_READ,
                               FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
        char c[4];
        DWORD got = 0ul;

        if (f != INVALID_HANDLE_VALUE) {
            if (ReadFile(f, c, 3ul, &got, 0) && got >= 3ul) {
                v9x_eg_fcv = (c[0] - '0') * 100 + (c[1] - '0') * 10 +
                             (c[2] - '0');
            }
            CloseHandle(f);
        }
    }
'''),
])
