"""Decode a V9XZGRB<n>.BIN (d3d_core.c v9x_d3d_frame_grab_depth) from the
Cezanne's SW_4KB_Z layout (gfx9_zorder.c) into PGM images and a block map.

usage: python -I tools/diag/zgrab.py V9XZGRB0.BIN outprefix
"""
import struct
import sys


def block(bytes_log2):
    xb = yb = 0
    for bit in range(bytes_log2, 12):
        is_x = ((bit - bytes_log2) & 1) == 0 if bit < 6 else (bit & 1) != 0
        if is_x:
            xb += 1
        else:
            yb += 1
    return 1 << xb, 1 << yb


def offset(bytes_log2, pitch, x, y):
    bw, bh = block(bytes_log2)
    off = 0
    xi = yi = 0
    for bit in range(bytes_log2, 12):
        is_x = ((bit - bytes_log2) & 1) == 0 if bit < 6 else (bit & 1) != 0
        if is_x:
            off |= ((x >> xi) & 1) << bit
            xi += 1
        else:
            off |= ((y >> yi) & 1) << bit
            yi += 1
    return off + ((y // bh) * (pitch // bw) + x // bw) * 4096


def align(v, a):
    return (v + a - 1) // a * a


def main():
    data = open(sys.argv[1], 'rb').read()
    out = sys.argv[2]
    magic, w, h, pitch, cell, stencil, fboff, nbytes = struct.unpack_from('<8I', data, 0)
    body = data[32:]
    print('w=%d h=%d pitch=%d cell=%d stencil=%d offset=%08X bytes=%d got=%d'
          % (w, h, pitch, cell, stencil, fboff, nbytes, len(body)))
    log2 = 2 if cell == 4 else 1
    zpitch = pitch // cell
    bw, bh = block(log2)
    zh = align(h, bh)
    full = len(body) // ((zpitch // bw) * 4096) * bh
    if full < h:
        print("body holds %d of %d rows; decoding those" % (full, h))
        h = full
        stencil = 0
    depth = []
    raw = []
    for y in range(h):
        row = []
        for x in range(w):
            o = offset(log2, zpitch, x, y)
            if cell == 4:
                v = struct.unpack_from('<I', body, o)[0]
                raw.append(v)
                d = v & 0xffffff
                row.append(d >> 16)
            else:
                v = struct.unpack_from('<H', body, o)[0]
                raw.append(v)
                row.append(v >> 8)
        depth.append(row)
    with open(out + '-depth.pgm', 'wb') as f:
        f.write(b'P5 %d %d 255\n' % (w, h))
        for row in depth:
            f.write(bytes(row))
    # Top bytes (a 32-bit cell's bits 31:24): anything there but 0 is
    # not a Z_24 value.
    if cell == 4:
        tops = {}
        for v in raw:
            tops[v >> 24] = tops.get(v >> 24, 0) + 1
        print('top byte histogram:', sorted(tops.items(), key=lambda t: -t[1])[:8])
    # Per-block summary: min, max of the depth's top 8 bits.
    print('block map (min/max of depth>>16, %dx%d blocks):' % (bw, bh))
    for by in range(0, h, bh):
        line = []
        for bx in range(0, w, bw):
            vals = [depth[y][x] for y in range(by, min(by + bh, h))
                    for x in range(bx, min(bx + bw, w))]
            line.append('%02x%02x' % (min(vals), max(vals)))
        print('%3d ' % by + ' '.join(line))
    if stencil:
        sbase = zpitch // bw * (zh // bh) * 4096
        spitch = align(w, 64)
        with open(out + '-stencil.pgm', 'wb') as f:
            f.write(b'P5 %d %d 255\n' % (w, h))
            for y in range(h):
                f.write(bytes(body[sbase + offset(0, spitch, x, y)]
                              if sbase + offset(0, spitch, x, y) < len(body) else 0
                              for x in range(w)))


main()
