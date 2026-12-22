"""parts.py <groups.py> <map> <obj> <txt> <bin> <a> <b>: samples of the copy split at
offsets a (end of the x,y loop) and b (end of the dword loop)."""
import sys, struct
g=sys.argv[1]; A,B=int(sys.argv[6],16),int(sys.argv[7],16); sys.argv=[g]+sys.argv[2:6]+['30']
exec(open(g).read().split("data = open(binf")[0])
data=open(binf,'rb').read(); s=[a for a,o,n in syms if n=='v9x_intel_hsw_fetch_copy_'][0]
e=[a for a in addrs if a>s][0]; c=[0,0,0]; n=0
for t,eip,cs in struct.iter_unpack('<III',data[:len(data)//12*12]):
    n+=1
    x=eip-hal[0]+0xB0400000
    if hal[0]<=eip<hal[0]+hal[1] and s<=x<e:
        x-=s; c[0 if x<=A else 1 if x<=B else 2]+=1
print('of the main thread: x,y and tests %.2f, dwords %.2f, after %.2f' % tuple(100.0*v/n for v in c))
