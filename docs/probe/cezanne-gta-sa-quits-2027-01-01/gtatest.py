# The throwaway driver: suspect n is off while C:\V9XDIAG\GTAn.ON exists.
R = 'C:/everything/velocity9x-wt/gtatest/src/display32/'


def sub(path, pairs):
    b = open(R + path, 'rb').read()
    crlf = b'\r\n' in b
    t = b.decode('utf-8').replace('\r\n', '\n')
    for old, new in pairs:
        assert t.count(old) == 1, (path, old[:70], t.count(old))
        t = t.replace(old, new)
    open(R + path, 'wb').write((t.replace('\n', '\r\n') if crlf else t).encode('utf-8'))


sub('ddhal_internal.h', [
    ('int v9x_fault_injected(void);', 'int v9x_fault_injected(void);\n/* TEST ONLY, never to be merged. */\nint v9x_gta_off(char suspect);')])
sub('ddhal_core.c', [
    ('int v9x_fault_injected(void)\n{', '''int v9x_gta_off(char suspect)
{
    char path[] = "C:\\\\V9XDIAG\\\\GTA0.ON";

    path[14] = suspect;
    return GetFileAttributesA(path) != 0xfffffffful;
}

int v9x_fault_injected(void)
{'''),
    # 13 modes at 16 bpp and the three standard ones at 32: the old list
    # but for its 8 bpp modes.
    ('    shared->info.dwNumModes = mode_count;',
     "    shared->info.dwNumModes = mode_count > 16ul && v9x_gta_off('1')\n"
     '                                  ? 16ul : mode_count;'),
    ('    if (address == 0ul) {\n        address = v9x_front_copy_lock(data);',
     "    if (address == 0ul && !v9x_gta_off('3')) {\n        address = v9x_front_copy_lock(data);"),
])
sub('d3d/d3d_core.c', [
    ('''                if (ops->limits != 0 &&
                    (ops->limits->dx9_features & V9X_D3D_DX9_CLIP_PLANES) !=
                        0ul) {''', '''                if (ops->limits != 0 && !v9x_gta_off('2') &&
                    (ops->limits->dx9_features & V9X_D3D_DX9_CLIP_PLANES) !=
                        0ul) {''')])
