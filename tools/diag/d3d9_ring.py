"""Print the last Direct3D 9 calls V9XD9TR kept (V9XD9TR.RNG), oldest first.

    python -I d3d9_ring.py V9XD9TR.RNG [count] [names to leave out, by commas]

One line a call: serial, thread, method, answer, four arguments. The call a
program died in is the one after the last. Device methods have their names, the
rest class.index as the tracer's log has them.
"""
import struct
import sys

CLASSES = ["d3d", "dev", "tex", "cube", "surf", "vb", "ib"]
DEVICE = {
    3: "TestCooperativeLevel", 14: "GetSwapChain", 17: "Present", 23: "CreateTexture",
    26: "CreateVertexBuffer", 27: "CreateIndexBuffer", 30: "UpdateSurface", 31: "UpdateTexture",
    34: "StretchRect", 35: "ColorFill", 37: "SetRenderTarget", 39: "SetDepthStencil",
    41: "BeginScene", 42: "EndScene", 43: "Clear", 44: "SetTransform", 47: "SetViewport",
    57: "SetRenderState", 65: "SetTexture", 67: "SetStageState", 69: "SetSampler",
    81: "DrawPrimitive", 82: "DrawIndexed", 83: "DrawPrimitiveUP", 84: "DrawIndexedUP",
    86: "CreateVertexDecl", 87: "SetVertexDecl", 89: "SetFVF", 91: "CreateVertexShader",
    92: "SetVertexShader", 94: "SetVsConstantF", 100: "SetStreamSource", 104: "SetIndices",
    106: "CreatePixelShader", 107: "SetPixelShader", 109: "SetPsConstantF",
}


def name_of(method):
    cls, index = method >> 16, method & 0xFFFF
    if cls == 1 and index in DEVICE:
        return DEVICE[index]
    return "%s.%d" % (CLASSES[cls] if cls < len(CLASSES) else "?", index)


def main(argv):
    with open(argv[1], "rb") as ring:
        data = ring.read()
    count = int(argv[2]) if len(argv) > 2 else 100
    leave_out = set(argv[3].split(",")) if len(argv) > 3 else set()
    calls = sorted(row for row in struct.iter_unpack("<8I", data[:len(data) & ~31]) if row[0])
    lines = ["%d %08X %-20s %08X  %08X %08X %08X %08X" % ((row[0], row[1], name_of(row[2])) + row[3:])
             for row in calls if name_of(row[2]) not in leave_out]
    print("%d calls kept" % len(calls))
    print("\n".join(lines[-count:]))


if __name__ == "__main__":
    main(sys.argv)
