"""List an AtomBIOS ROM's GPIO_I2C_Info entries (atombios.h layouts)."""
import struct
import sys

rom = open(sys.argv[1], "rb").read()
u16 = lambda o: struct.unpack_from("<H", rom, o)[0]
header = u16(0x48)
data_master = u16(header + 0x20)
gpio = u16(data_master + 4 + 10 * 2)          # GPIO_I2C_Info, index 10
size = u16(gpio)
print("rom header %04X data master %04X GPIO_I2C_Info %04X size %d frev %d crev %d"
      % (header, data_master, gpio, size, rom[gpio + 2], rom[gpio + 3]))
count = (size - 4) // 27
for i in range(count):
    o = gpio + 4 + i * 27
    regs = struct.unpack_from("<8H", rom, o)
    i2c_id = rom[o + 16]
    shifts = rom[o + 17:o + 25]
    print("%d id %02X mux %d hw %d eng %d  clk mask/en/y/a %04X %04X %04X %04X  "
          "data %04X %04X %04X %04X  shifts %s"
          % (i, i2c_id, i2c_id & 15, i2c_id >> 7, (i2c_id >> 4) & 7,
             *[r * 4 for r in regs], " ".join("%d" % s for s in shifts)))
