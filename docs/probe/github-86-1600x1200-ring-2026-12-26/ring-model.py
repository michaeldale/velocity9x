"""Which copy first puts a whole unread lap in the ring, before the fix.
A fresh engine: one 16-dword fence, then copies of ROWS rows, 36 a submission."""
R = 8192
def run(rows, limit=2000):
    pos, seq, since = 16, 1, 0      # since: dwords put since position 0 with the engine idle
    lap = False
    for copy in range(1, limit):
        left = rows
        while left:
            n = min(36, left); left -= n
            size = (n * 7 + 4 + 15) // 16 * 16
            if pos + size > R:
                pos, lap, since = 0, True, seq
            if pos == 0:
                lap, since = True, seq
            pos += size; seq += 1
            if pos == R:
                pos = 0
                if lap and seq - since == 32:
                    return copy, since, seq
                lap = False
    return None
for rows in (600, 768, 1024, 1050, 1080, 1152, 1200, 1280):
    r = run(rows)
    print(rows, 'rows:', 'copy %d, fence stays %#x, waits for %#x' % r if r else 'never in 2000 copies')
