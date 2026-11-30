import sys,struct,json,zlib,lzma,os
ents=[];blob=b''
sys.path.insert(0,'.')
from lib import P
for city in ('la','tokyo'):
    rep=json.load(open('x/report_%s.json'%city))
    for cond,r in [(t+'_'+w,rep[t+'_'+w]) for t in ('dawn','dusk','midnight') for w in ('clear','cloudy','rainy')]:
        z=open('x/out_%s_%s.bin'%(city,cond),'rb').read()
        import sys;sys.path.insert(0,'.')
        ents.append((len(ents)+1,z,r['raw']))
n=len(ents);hdr=8+16*n;off=hdr;out=b'CLT1'+struct.pack('<I',n)
assert len(set(e[0] for e in ents))==n
for k,z,raw in ents:
    out+=struct.pack('<IIII',k,off,len(z),raw);off+=len(z)
out+=b''.join(e[1] for e in ents)
open('../../game/citylight.bin','wb').write(out);print('entries',n,'size',len(out))
raw=zlib.decompress(ents[0][1],-15)
print('one raw',len(raw),'zlib',len(ents[0][1]),'lzma',len(lzma.compress(raw,preset=9)))
a=[zlib.decompress(e[1],-15) for e in ents[:3]]
print('three together lzma',len(lzma.compress(a[0]+a[1]+a[2],preset=9)),'zlib separately',sum(len(e[1]) for e in ents[:3]))
