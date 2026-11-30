"""LA: world-space map from every Remix vertex (each instance row too) onto MC2's triangles, world-space, whichever model holds them."""
import sys;sys.path.insert(0,".")
from tmpl import *
import time,re
T=TMC2('dusk_clear');xm=TMC2.xm
# hood instance matrices
INST=[]
for k,v in xm.items():
    if k.endswith('.hood'):
        t=v.decode('latin1')
        for mm in re.finditer(r'instance_component \d+ \{\s*type: (\S+)\s*owner: (\S+)\s*extension: (\S+)\s*(\S+)\s+(\S+)\s+(\S+)\s*(\S+)\s+(\S+)\s+(\S+)\s*(\S+)\s+(\S+)\s+(\S+)\s*(\S+)\s+(\S+)\s+(\S+)',t):
            g=mm.groups();INST.append((g[0],g[1],g[2],np.array(list(map(float,g[3:15]))).reshape(4,3)))
print('inst',len(INST))
ENT=[];VP=[];TR=[];PEN=[];off=0   # entry: cpv name, nverts
def add(cpv,pos,tris,pen):
    global off
    ENT.append((cpv,len(pos)));VP.append(pos.astype(np.float32));TR.append(tris+off);PEN.append(np.full(len(tris),pen,dtype=np.float32));off+=len(pos)
for k in xm:
    mm=re.match(r'(.*)_(\d)_(main|refl|emissive)\.xmod$',k)
    if not mm or '/' in k:continue
    nm,l,kd=mm.group(1),int(mm.group(2)),mm.group(3)
    if '#geom' in nm:
        g=TMC2.geom(k)
        if len(g['tris']):add('%s_%d_%s'%(nm,l,kd),g['pos'],g['tris'],0.0 if l==0 else 0.2)
for typ,owner,ext,M in INST:
    for l,kd,pen in ((0,'main',0.0),(0,'refl',0.0),(1,'main',0.2)):
        k='%s_%d_%s.xmod'%(typ,l,kd)
        if k not in xm:continue
        g=TMC2.geom(k)
        if not len(g['tris']):continue
        add('%s_%s%s_%d_%s'%(owner,typ,ext,l,kd),g['pos']@M[:3]+M[3],g['tris'],pen)
VP=np.concatenate(VP);TR=np.concatenate(TR);PEN=np.concatenate(PEN)
print('template world verts',len(VP),'tris',len(TR))
A,B,C=VP[TR[:,0]],VP[TR[:,1]],VP[TR[:,2]]
FN=np.cross(B-A,C-A);l=np.linalg.norm(FN,axis=1,keepdims=True);l[l==0]=1;FN=FN/l
LO=np.minimum(np.minimum(A,B),C);HI=np.maximum(np.maximum(A,B),C)
r=Remix('x/r_la_dusk_clear.psppck')
secs=r.p
# Remix instance matrices
p=r.p;ns=p.u(0x94)[0];so=p.off(p.u(0x98)[0]);RM=collections.defaultdict(dict)
for i in range(ns):
    a,nn,b,mm_,c=p.u(so+i*20,5)
    for k in range(mm_):
        o=p.off(c)+k*0x70;v=p.u(o,7);mo=p.off(v[4]);nm=p.cstr(p.off(p.u(mo+0xc)[0]))
        f=p.f(o+0x20,16);RM[nm][p.u(o+0x1c)[0]]=np.array([f[0:3],f[4:7],f[8:11],p.f(o+0x50,3)])
def search(W,Nn):
    # W: world verts n x3, Nn normals; -> tv(n,3), b(n,3), d(n)
    n=len(W);tv=np.zeros((n,3),np.int32);bb=np.zeros((n,3),np.float32);dd=np.full(n,1e9,np.float32)
    order=np.lexsort((np.floor(W[:,2]/24),np.floor(W[:,0]/24)));CH=48
    for i in range(0,n,CH):
        ix=order[i:i+CH];Q=W[ix];lo=Q.min(0)-1.5;hi=Q.max(0)+1.5
        s=np.nonzero((HI[:,0]>=lo[0])&(LO[:,0]<=hi[0])&(HI[:,2]>=lo[2])&(LO[:,2]<=hi[2])&(HI[:,1]>=lo[1])&(LO[:,1]<=hi[1]))[0]
        if not len(s):continue
        d2,u,v,z=closest(Q,A[s],B[s],C[s])
        sc=np.sqrt(d2)+1.0*(1-Nn[ix]@FN[s].T)+PEN[s][None]
        j=sc.argmin(1);rr=np.arange(len(Q))
        tv[ix]=TR[s[j]];bb[ix]=np.stack([u[rr,j],v[rr,j],z[rr,j]],1);dd[ix]=np.sqrt(d2[rr,j])
    return tv,bb,dd
Mp={};t0=time.time();st=collections.Counter();n=0
for nm,m in r.models.items():
    for q in r.slots(nm):
        if 'pos' not in q or not len(q['tris']):continue
        Nn=vnormals(q['pos'],q['tris'])
        if m['kind']==0:
            tv,bb,dd=search(q['pos'],Nn);Mp[(nm,q['slot'])]=dict(rows=[(tv,bb,dd)])
            st['block verts']+=len(dd);st['block ok']+=int((dd<.5).sum())
        else:
            rows={}
            for idx,_ in m['insts']:
                R=RM[nm][idx];W=(q['pos']-m['ctr'])@R[:3]+R[3];NW=Nn@R[:3]
                tv,bb,dd=search(W,NW);rows[idx]=(tv,bb,dd)
                st['inst verts']+=len(dd);st['inst ok']+=int((dd<.5).sum())
            Mp[(nm,q['slot'])]=dict(rows=rows)
    n+=1
    if n%100==0:print(n,time.time()-t0,st,flush=True)
print(st,time.time()-t0)
pickle.dump(dict(M=Mp,ENT=ENT,nv=len(VP)),open('x/map_la2.pkl','wb'),protocol=4)
