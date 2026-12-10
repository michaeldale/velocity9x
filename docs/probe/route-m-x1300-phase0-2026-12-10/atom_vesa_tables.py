"""List an AtomBIOS image's data tables 3 (StandardVESA_Timing) and 13
(VESA_ToInternalModeLUT): offset, size, revision, and for table 3 the
timing entries (ATOM_MODE_TIMING, 32 bytes each in the revisions Linux
knows: usCRTC_H_Total, H_Disp, ..., usPixelClk at 22, susModeMiscInfo...).
Read-only, offline."""
import struct
import sys

NAMES = {3: 'StandardVESA_Timing', 13: 'VESA_ToInternalModeLUT', 6: 'LCD_Info'}

def u16(b, o):
    return struct.unpack_from('<H', b, o)[0]

def main(path):
    rom = open(path, 'rb').read()
    hdr = u16(rom, 0x48)
    if rom[hdr + 4:hdr + 8] != b'ATOM':
        print(path, 'no ATOM header')
        return
    data_list = u16(rom, hdr + 0x20)
    print(path, 'bytes', len(rom), 'header', hex(hdr), 'data list', hex(data_list))
    for index in (3, 6, 13):
        off = u16(rom, data_list + 4 + index * 2)
        if off == 0:
            print(' ', index, NAMES[index], 'absent')
            continue
        size = u16(rom, off)
        frev, crev = rom[off + 2], rom[off + 3]
        print(' ', index, NAMES[index], 'at', hex(off), 'size', size, 'rev', '%d.%d' % (frev, crev))
        if index == 3:
            # ATOM_MODE_TIMING: 16 words then misc; 36 bytes in rev 1.x?
            body = off + 4
            entry = 32
            count = (size - 4) // entry
            for i in range(min(count, 40)):
                e = body + i * entry
                h_total, h_disp = u16(rom, e), u16(rom, e + 2)
                v_total, v_disp = u16(rom, e + 8), u16(rom, e + 10)
                clk = u16(rom, e + 16)
                print('    %2d  %4dx%-4d  total %4dx%-4d  clk %d0 kHz' % (i, h_disp, v_disp, h_total, v_total, clk))
        if index == 13:
            body = off + 4
            for i in range((size - 4) // 2):
                print('    lut', i, hex(u16(rom, body + i * 2)))

for p in sys.argv[1:]:
    main(p)
