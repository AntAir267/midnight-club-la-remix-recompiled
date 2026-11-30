"""Geometry map, once per city: python3 mapb.py tokyo|la"""
import sys;sys.path.insert(0,".")
from tmpl import *
import time,hashlib,glob
city=sys.argv[1]
conds=['%s_%s'%(t,w) for t in ('dawn','dusk','midnight') for w in ('clear','cloudy','rainy')]
r=Remix('x/r_%s_dusk_clear.psppck'%city)
# geometry the same in every condition?
def geohash(R):
    H={}
    for nm in R.models:
        h=hashlib.md5()
        for q in R.slots(nm):
            if 'pos' in q:h.update(np.round(q['pos'],3).tobytes());h.update(bytes([q['slot']]))
        H[nm]=h.hexdigest()
    return H
g0=geohash(r)
for c in conds:
    if c=='dusk_clear':continue
    R=Remix('x/r_%s_%s.psppck'%(city,c));g=geohash(R)
    print(c,'models',len(g),'same names',list(g)==list(g0),'differ',sum(g[n]!=g0.get(n) for n in g),[n for n in g if g[n]!=g0.get(n)][:4],flush=True)
    del R
T=(TMC3 if city=='tokyo' else TMC2)('dusk_clear')
M={};st=collections.Counter();t0=time.time();Dall=[]
for nm,m in r.models.items():
    if not T.has(nm):st['no template model']+=1;st['no template model verts']+=sum(q.get('nv',0) for q in r.slots(nm));continue
    im=T.instmap(nm,m['insts']) if m['kind']==1 else None
    for q in r.slots(nm):
        if 'pos' not in q or len(q['tris'])==0:continue
        parts=T.parts(nm,q['slot'])
        if not parts:continue
        off=0;P_=[];Tr=[];Pen=[];own=[]
        for i,pt in enumerate(parts):
            P_.append(pt['pos']);Tr.append(pt['tris']+off);Pen.append(np.full(len(pt['tris']),pt['pen']));off+=len(pt['pos'])
        P_=np.concatenate(P_);Tr=np.concatenate(Tr);Pen=np.concatenate(Pen)
        rn=vnormals(q['pos'],q['tris']);tn=fnormals(P_,Tr)
        # match with slot penalty
        N=len(q['pos']);A,B,C=P_[Tr[:,0]],P_[Tr[:,1]],P_[Tr[:,2]]
        ti=np.zeros(N,int);bb=np.zeros((N,3));dd=np.zeros(N)
        for i in range(0,N,96):
            Q=q['pos'][i:i+96];d2,u,v,z=closest(Q,A,B,C)
            sc=np.sqrt(d2)+1.0*(1-rn[i:i+96]@tn.T)+Pen[None]
            j=sc.argmin(1);rr=np.arange(len(Q));ti[i:i+96]=j;bb[i:i+96]=np.stack([u[rr,j],v[rr,j],z[rr,j]],1);dd[i:i+96]=np.sqrt(d2[rr,j])
        M[(nm,q['slot'])]=dict(keys=[pt['key'] for pt in parts],lens=[len(pt['pos']) for pt in parts],tv=Tr[ti].astype(np.int32),b=bb.astype(np.float32),d=dd.astype(np.float32),im=im)
        Dall.append(dd);st['mapped verts']+=N;st['mapped verts d<0.5']+=int((dd<.5).sum())
        if m['kind']==1 and im is not None:st['inst rows']+=len(m['insts']);st['inst rows matched']+=len(im)
    if len(M)%100==0:print(len(M),time.time()-t0,flush=True)
Dall=np.concatenate(Dall);print(st,'dist pct',np.percentile(Dall,[50,90,95,99]),time.time()-t0)
pickle.dump(M,open('x/map_%s.pkl'%city,'wb'))
