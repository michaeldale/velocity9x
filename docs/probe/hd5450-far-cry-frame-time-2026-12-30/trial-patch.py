"""Throwaway trial: the ring's read pointer remembered, read again only when
the room it leaves is too little. Undo with git checkout of eg_cp.c."""
p = 'C:/everything/velocity9x-wt/hd5450/src/display32/engines/eg_cp.c'
raw = open(p, 'rb').read().decode('utf-8')
nl = '\r\n' if '\r\n' in raw else '\n'
t = raw.replace('\r\n', '\n')
def one(old, new):
    global t
    assert t.count(old) == 1, (t.count(old), old[:60])
    t = t.replace(old, new)
one('/* Dwords the CP has not yet read, between its read pointer and ours. */',
    '/* TRIAL */\nstatic DWORD v9x_eg_cp_rptr_known;\n\n'
    '/* Dwords the CP has not yet read, between its read pointer and ours. */')
one('                 (V9X_EG_CP_RING_DWORDS - 1ul);\n\n    return (v9x_eg_cp_wptr - rptr)',
    '                 (V9X_EG_CP_RING_DWORDS - 1ul);\n\n'
    '    v9x_eg_cp_rptr_known = rptr;\n    return (v9x_eg_cp_wptr - rptr)')
one('    for (spins = 0ul; spins < V9X_EG_CP_SPINS; ++spins) {\n'
    '        if (V9X_EG_CP_RING_DWORDS - 1ul - v9x_eg_cp_pending() >= needed) {',
    '    spins = 0ul;\n'
    '    if (V9X_EG_CP_RING_DWORDS - 1ul -\n'
    '            ((v9x_eg_cp_wptr - v9x_eg_cp_rptr_known) &\n'
    '             (V9X_EG_CP_RING_DWORDS - 1ul)) < needed)\n'
    '    for (spins = 0ul; spins < V9X_EG_CP_SPINS; ++spins) {\n'
    '        if (V9X_EG_CP_RING_DWORDS - 1ul - v9x_eg_cp_pending() >= needed) {')
one('    entry->rptr_seen = v9x_eg_cp_read32(V9X_EG_CP_RB_RPTR);',
    '    entry->rptr_seen = v9x_eg_cp_rptr_known;')
open(p, 'wb').write(t.replace('\n', nl).encode('utf-8'))
