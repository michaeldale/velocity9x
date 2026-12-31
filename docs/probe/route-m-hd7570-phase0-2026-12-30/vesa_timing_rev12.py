import struct, sys
r = open(sys.argv[1], 'rb').read()
w = lambda a: struct.unpack_from('<H', r, a)[0]
dl = w(w(0x48)+0x20)
a = w(dl+4+6)
assert r[a+2:a+4] == b'\x01\x02'
for i in range((w(a)-4)//28):
    e = a+4+28*i
    c, ha, hb, va, vb, hso, hsw, vso, vsw, ih, iv = struct.unpack_from('<11H', r, e)
    tot = (ha+hb)*(va+vb)
    print('%2d %04X %4dx%-4d tot %4dx%-4d hs +%d,%d vs +%d,%d %6.2f MHz = %5.2f Hz misc %04X int %02X tag %d' % (
        i, e, ha, va, ha+hb, va+vb, hso, hsw, vso, vsw, c/100, c*10000/tot if tot else 0, w(e+24), r[e+26], r[e+27]))
# where the image names the VBE function and the table
import re
for pat, name in ((b'\x80\xfc\x4f', 'cmp ah,4F'), (b'\x3d\x01\x4f', 'cmp ax,4F01'), (b'\x3c\x01', 'cmp al,1'),
                  (struct.pack('<H', a), 'table3 ptr'), (b'\x3d\x15\x4f', 'cmp ax,4F15'), (b'\xbb\x00', 'mov bx,00xx')):
    hits = [m.start() for m in re.finditer(re.escape(pat), r)]
    print(name, ' '.join('%04X' % x for x in hits[:30]))
