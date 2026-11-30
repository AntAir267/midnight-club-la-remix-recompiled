"""Template readers, one interface: T.parts(name) -> list of part dicts {pos,tris,pen(ality)}, T.cols(name,part_index,inst or None) -> n x 3 RGB;
T.instmap(name, [(idx,pos)...]) -> {remix idx: template inst id}"""
import sys,os,re,pickle,struct
sys.path.insert(0,".")
sys.path.insert(0,'../formats')
from lib import *
from angelfmt import read_toc,decode_names,unpack
class TMC3:
    def __init__(s,cond):
        s.x=MC3('x/m_tokyo_%s.xbck'%cond)
    def has(s,nm):return nm in s.x.models
    def parts(s,nm,slot=None):
        out=[]
        for q in s.x.slots(nm):
            if len(q['tris'])==0:continue
            out.append(dict(pos=q['pos'],tris=q['tris'],pen=0.0 if q['slot']==slot else 0.3,key=q['slot']))
        return out
    def cols(s,nm,key,inst):
        for q in s.x.slots(nm):
            if q['slot']==key:
                if q['nc']<=1 or inst is None:
                    if inst is None and q['nc']>1:
                        return np.mean([s.x.cols(q,i)[:,:3] for i in range(q['nc'])],0)
                    return s.x.cols(q,0)[:,:3]
                return s.x.cols(q,inst)[:,:3]
    def instmap(s,nm,insts):
        T=s.x.models[nm]['insts'];out={}
        if not T:return out
        P_=np.array([t[1] for t in T])
        for idx,pos in insts:
            d=np.abs(P_-pos).max(1);j=d.argmin()
            if d[j]<0.5:out[idx]=T[j][0]
        return out
class TMC2:
    models=None
    def __init__(s,cond):
        if not os.path.exists('x/mc2/dir.txt'): sys.exit('run m2b.py MC2_DIR first (it records the MC2 folder)')
        G=os.path.join(open('x/mc2/dir.txt').read().strip(),'city/losangeles/%s/losangeles_%s_cpvs.dat'%(cond,cond))
        s.f=open(G,'rb');m,e,nb=read_toc(s.f);n=decode_names(m,e,nb)
        s.idx={os.path.basename(a)[:-6]:b for a,b in zip(n,e)}
        if TMC2.models is None:
            xm=pickle.load(open('x/mc2/models.pkl','rb'));TMC2.xm=xm;TMC2.models={};TMC2.geo={}
            TMC2.inst={}
            for k,v in xm.items():
                if k.endswith('.hood'):
                    t=v.decode('latin1')
                    for mm in re.finditer(r'instance_component \d+ \{\s*type: (\S+)\s*owner: (\S+)\s*extension: (\S+)\s*\S+\s+\S+\s+\S+\s*\S+\s+\S+\s+\S+\s*\S+\s+\S+\s+\S+\s*(\S+)\s+(\S+)\s+(\S+)',t):
                        TMC2.inst.setdefault(mm.group(1),[]).append((mm.group(2),mm.group(3),np.array(list(map(float,mm.groups()[3:])))))
    def has(s,nm):
        return any((nm+'_%d_%s.xmod'%(l,k)) in TMC2.xm for l in (0,1) for k in ('main','refl','emissive'))
    @staticmethod
    def geom(fn):
        if fn in TMC2.geo:return TMC2.geo[fn]
        L=TMC2.xm[fn].decode('latin1').split('\n')
        V=[];packets=[];cur=None;mode=0
        for l in L:
            if l.startswith('v\t'):V.append(tuple(map(float,l.split('\t')[1:4])))
            elif l.startswith('packet'):cur=dict(adj=[],prims=[]);packets.append(cur)
            elif l.startswith('\tadj') and cur is not None:cur['adj'].append(int(l.split()[1]))
            elif (l.startswith('\tstr') or l.startswith('\tstp')) and cur is not None:cur['prims'].append(list(map(int,l.split()[2:])))
            elif l.startswith('\ttri') and cur is not None:
                cur['prims'].append(list(map(int,l.split()[2:])))
        V=np.array(V,dtype=np.float64);pos=[];tris=[];off=0
        for p in packets:
            pos.append(V[p['adj']])
            for pr in p['prims']:
                for t in range(len(pr)-2):
                    a,b,c=pr[t],pr[t+1],pr[t+2]
                    if a!=b and b!=c and a!=c:tris.append((a+off,b+off,c+off) if t&1==0 else (b+off,a+off,c+off))
            off+=len(p['adj'])
        r=dict(pos=np.concatenate(pos) if pos else np.zeros((0,3)),tris=np.array(tris,dtype=np.int64).reshape(-1,3))
        TMC2.geo[fn]=r;return r
    def parts(s,nm,slot=None):
        out=[]
        for l,k in ((0,'main'),(0,'refl'),(0,'emissive'),(1,'main'),(1,'refl')):
            fn=nm+'_%d_%s.xmod'%(l,k)
            if fn in TMC2.xm:
                g=TMC2.geom(fn)
                if len(g['tris']):out.append(dict(pos=g['pos'],tris=g['tris'],pen=0.0 if l==0 else 0.2,key=(l,k)))
        return out
    def _cpv(s,name):
        e=s.idx.get(name)
        if e is None:return None
        b=unpack(s.f,e);n=struct.unpack_from('<I',b,4)[0];o=12-4;out=[]
        for i in range(n):
            c=struct.unpack_from('<I',b,o)[0];o+=4;out.append(np.frombuffer(b,dtype=np.uint8,count=c*4,offset=o).reshape(c,4));o+=c*4
        return np.concatenate(out).astype(np.float32)
    ORDER='bgr'
    def cols(s,nm,key,inst):
        l,k=key
        if inst is None:
            c=s._cpv(nm+'_%d_%s'%(l,k))
            if c is None:
                # shared-colour instance slot: average of the instances
                A=[]
                for owner,ext,pos in TMC2.inst.get(nm,[])[:64]:
                    d=s._cpv('%s_%s%s_%d_%s'%(owner,nm,ext,l,k))
                    if d is not None:A.append(d)
                if not A:return None
                c=np.mean(A,0)
        else:
            owner,ext=inst
            c=s._cpv('%s_%s%s_%d_%s'%(owner,nm,ext,l,k))
            if c is None:return None
        return c[:,[2,1,0]] if s.ORDER=='bgr' else c[:,:3]
    def instmap(s,nm,insts):
        T=TMC2.inst.get(nm,[]);out={}
        if not T:return out
        P_=np.array([t[2] for t in T])
        for idx,pos in insts:
            d=np.abs(P_-pos).max(1);j=d.argmin()
            if d[j]<0.5:out[idx]=(T[j][0],T[j][1])
        return out
