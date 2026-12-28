import re,sys
def load(t):
    s=open(t+'-3dmark2000.txt',encoding='utf-8').read()
    return [tuple(map(int,m)) for m in re.findall(r'tick=(\d+) flips=(\d+) draws=(\d+)',s)]
for t in ('off','all2','all3'):
    r=load(t); a=r[0]
    for w in (25,97):
        b=min(r,key=lambda x:abs(x[0]-a[0]-w*1000))
        print(t,w,'s: %.2f fps'%((b[1]-a[1])*1000/(b[0]-a[0])), 'draws/s %.0f'%((b[2]-a[2])*1000/(b[0]-a[0])))
    b=min(r,key=lambda x:abs(x[1]-55)); print(t,'to flip',b[1],'%.1f s'%((b[0]-a[0])/1000),'draws',b[2])
