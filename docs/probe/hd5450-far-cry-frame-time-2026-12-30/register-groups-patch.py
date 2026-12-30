"""Throwaway, on top of variants.py's file switch: groups of registers always
put. 1 constant sizes and addresses, 2 shader programs, 4 colour, 8 depth,
16 interpolants, 32 clip, viewport, scissor and setup, 64 all others."""
root = 'C:/everything/velocity9x-wt/hd5450/'
name = 'src/chipsets/ati/evergreen/eg_3d.c'
raw = open(root + name, 'rb').read().decode('utf-8')
nl = '\r\n' if '\r\n' in raw else '\n'
t = raw.replace('\r\n', '\n')
def one(old, new):
    global t
    assert t.count(old) == 1, (t.count(old), old[:70])
    t = t.replace(old, new)
one('void v9x_eg_pm4_shadow_forget(struct v9x_eg_pm4_shadow *shadow)\n',
    '''v9x_u32 v9x_eg_fcv = 0ul;

static v9x_u32 v9x_eg_fcv_group(v9x_u32 r)
{
    if (r == 0x50ul || r == 0x60ul || r == 0x250ul || r == 0x260ul) {
        return 1ul;
    }
    if (r >= 0x210ul && r <= 0x21aul) {
        return 2ul;
    }
    if ((r >= 0x318ul && r <= 0x326ul) || r == 0x8eul || r == 0x1e0ul ||
        (r >= 0x104ul && r <= 0x108ul) || r == 0x10eul) {
        return 4ul;
    }
    if ((r >= 0x10ul && r <= 0x17ul) || r == 0x200ul || r == 0x203ul ||
        r == 0x10cul || r == 0x10dul) {
        return 8ul;
    }
    if (r >= 0x187ul && r <= 0x1b8ul) {
        return 16ul;
    }
    if (r == 0xcul || r == 0xdul || r == 0x81ul || r == 0x82ul ||
        r == 0x90ul || r == 0x91ul || r == 0xb4ul || r == 0xb5ul ||
        (r >= 0x10ful && r <= 0x114ul) || (r >= 0x204ul && r <= 0x206ul) ||
        r == 0x302ul) {
        return 32ul;
    }
    return 64ul;
}

void v9x_eg_pm4_shadow_forget(struct v9x_eg_pm4_shadow *shadow)
''')
one('                if (shadow->have_stamp[reg] == shadow->epoch &&\n',
    '                if ((v9x_eg_fcv & v9x_eg_fcv_group(reg)) == 0ul &&\n'
    '                    shadow->have_stamp[reg] == shadow->epoch &&\n')
open(root + name, 'wb').write(t.replace('\n', nl).encode('utf-8'))
