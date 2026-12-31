import struct,sys,zlib
d=open(sys.argv[1],'rb').read(); w,h,p,c=struct.unpack('<4I',d[:16]); t=struct.unpack('<256I',d[16:1040]); px=d[1040:]
pal=[bytes((((v>>20)&1023)>>2,((v>>10)&1023)>>2,(v&1023)>>2)) for v in t]
raw=b''.join(b'\0'+b''.join(pal[b] for b in px[y*w:(y+1)*w]) for y in range(h))
def ch(n,b): return struct.pack('>I',len(b))+n+b+struct.pack('>I',zlib.crc32(n+b))
open(sys.argv[2],'wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>2I5B',w,h,8,2,0,0,0))+ch(b'IDAT',zlib.compress(raw))+ch(b'IEND',b''))
print(w,h,'stride',p,'control %08X'%c,'colours used',len(set(px)))
