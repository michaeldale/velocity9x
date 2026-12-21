import struct, sys

# V9XPROF.BIN: (tick ms, eip, cs) records. Prints one line per window with
# each class's count: F = the GCN fence read (GPU wait), D = KERNEL32's
# VWIN32 Int 21h dispatch return (DOS file I/O), H = other V9XHAL code,
# R = D3D9.DLL, K = other KERNEL32, O = anything else.
data = open(sys.argv[1], 'rb').read()
window = int(sys.argv[2]) if len(sys.argv) > 2 else 10
fence = int(sys.argv[3], 16) if len(sys.argv) > 3 else 0xB04508AA
rows = {}
for i in range(len(data) // 12):
    tick, eip, cs = struct.unpack_from('<III', data, i * 12)
    if eip == fence:
        k = 'F'
    elif eip == 0xBFF712C5:
        k = 'D'
    elif 0xB0400000 <= eip < 0xB0946000:
        k = 'H'
    elif 0x00570000 <= eip < 0x0070D000:
        k = 'R'
    elif 0xBFF70000 <= eip < 0xBFFE3000:
        k = 'K'
    else:
        k = 'O'
    w = tick // window
    rows.setdefault(w, {})
    rows[w][k] = rows[w].get(k, 0) + 1
for w in sorted(rows):
    print('%5d ms  %s' % (w * window, ' '.join('%s%d' % (k, v) for k, v in sorted(rows[w].items()))))
