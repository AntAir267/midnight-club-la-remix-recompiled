import sys,os,glob,collections,zlib,struct,re,pickle
sys.path.insert(0,'../formats')
from angelfmt import *
# m2b.py MC2_DIR: the folder of the player's Midnight Club 2 (holding assets_p.dat and city/). Its path is kept in x/mc2/dir.txt for tmpl.py.
if len(sys.argv) < 2: sys.exit('usage: m2b.py MC2_DIR')
G=os.path.join(sys.argv[1], '')
f=open(G+'assets_p.dat','rb');m,e,nb=read_toc(f);n2=decode_names(m,e,nb)
os.makedirs('x/mc2',exist_ok=True)
open('x/mc2/dir.txt','w').write(G)
xm={}
for x,ent in zip(n2,e):
    if x.startswith('city/losangeles/') and x.endswith(('.xmod','.hood','.cc')):
        xm[x[len('city/losangeles/'):].replace('models/','')]=unpack(f,ent)
pickle.dump(xm,open('x/mc2/models.pkl','wb'))
print(len(xm))
print(collections.Counter(re.sub(r'.*_(\d)_(\w+)\.xmod',r'\1 \2',k) for k in xm if k.endswith('.xmod')))
c=xm['l_santamonica_blk_14_x#geom_0_refl.xmod'].decode('latin1')
i=c.find('\nadj');print(c[:200]);print(c[i-100:i+500]);i=c.find('\nprim');print(c[i:i+500]);print(c[-300:])
g=open(G+'city/losangeles/dusk_clear/losangeles_dusk_clear_cpvs.dat','rb');m,e2,nb=read_toc(g);n=decode_names(m,e2,nb)
print(len(n))
for x,ent in zip(n,e2):
    if 'l_santamonica_blk_14' in x:
        b=unpack(g,ent);print(x,len(b),struct.unpack_from('<III',b),b[12:32].hex(' '))
print(collections.Counter(re.sub(r'.*_(\d)_(\w+)\.xbcpv',r'\1 \2',k) for k in n))
print([x for x in n if '_inst_' not in x][:5],sum('_inst_' in x for x in n))
print(xm['l_santamonica_blk_14_x#geom.cc'][:200])
h=xm['l_santamonica.hood'].decode('latin1');i=h.find('instance_component');print(h[i:i+500])
