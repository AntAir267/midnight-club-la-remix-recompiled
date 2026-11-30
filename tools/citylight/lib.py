import sys,struct,zlib,numpy as np,collections
class P:
    def __init__(s,path):
        s.b=open(path,'rb').read();s.base=struct.unpack_from('<I',s.b,0)[0];s.size=len(s.b)
    def off(s,p):return p-s.base+0x80
    def isp(s,p):return s.base<=p<s.base+s.size-0x80
    def u(s,o,n=1):return struct.unpack_from('<%dI'%n,s.b,o)
    def f(s,o,n=1):return struct.unpack_from('<%df'%n,s.b,o)
    def cstr(s,o):
        e=s.b.index(b'\0',o);return s.b[o:e].decode('latin1')
class Remix:
    def __init__(s,path):
        p=s.p=P(path);d=zlib.decompressobj();s.pool=d.decompress(p.b[p.off(p.u(0x80+0x30c)[0]):])
        s.models={};ns=p.u(0x94)[0];so=p.off(p.u(0x98)[0])
        for i in range(ns):
            a,nn,b,mm,c=p.u(so+i*20,5)
            for kind,(cnt,base,sz) in enumerate([(nn,b,28),(mm,c,0x70)]):
                for k in range(cnt):
                    o=p.off(base)+k*sz;v=p.u(o,7);mo=p.off(v[4]);nm=p.cstr(p.off(p.u(mo+0xc)[0]))
                    m=s.models.get(nm)
                    if m is None:
                        m=s.models[nm]=dict(kind=kind,mo=mo,ctr=np.array(p.f(mo+0x30,3)),flags=[],insts=[],slots=None,order=len(s.models))
                    m['flags'].append(v[3])
                    if kind==1:
                        m['insts'].append((p.u(o+0x1c)[0],np.array(p.f(o+0x50,3))))
    def slots(s,nm):
        m=s.models[nm]
        if m['slots'] is not None:return m['slots']
        p=s.p;out=[]
        for kk,k in enumerate(p.u(m['mo']+0x44,5)):
            if not k:continue
            g=p.off(k);f=p.u(g,10);cnt=f[9]&0x3fff;st=f[8]&31;vt=f[7]>>8;sc=p.f(g+0x28,3)
            raw=p.b[p.off(f[4]):p.off(f[4])+cnt*st] if f[4] else s.pool[f[5]:f[5]+cnt*st]
            q=dict(slot=kk,g=g,vt=vt,st=st,nv=cnt,poolofs=None if f[4] else f[5],addr=f[4],cptr=f[3])
            if vt==0x111:
                r=np.frombuffer(raw,dtype=np.dtype([('u','u1'),('v','u1'),('c','<u2'),('x','<i2'),('y','<i2'),('z','<i2')]))
                q['col565']=r['c'].copy()
            elif st==8:
                r=np.frombuffer(raw,dtype=np.dtype([('u','u1'),('v','u1'),('x','<i2'),('y','<i2'),('z','<i2')]))
            else:
                q['weird']=1;out.append(q);continue
            q['pos']=np.stack([r['x'],r['y'],r['z']],1)/32768*sc[0]+m['ctr']
            nb=f[6]>>24;mats=struct.unpack_from('<%dH'%nb,p.b,p.off(f[2]));q['mats']=mats
            tris=[];tm=[];ix=None
            if vt&0x1800:
                base=(s.pool[f[5]+cnt*st:] if not f[4] else p.b[p.off(f[4])+cnt*st:])
                last=0
                for bi in range(nb):
                    bt=p.u(p.off(f[1])+bi*12,3)
                    for j in range(bt[1]&0x7fff):
                        a0,c0=struct.unpack_from('<HH',p.b,p.off(bt[0])+j*4);last=max(last,a0+c0)
                ix=np.frombuffer(base,dtype=np.uint8 if vt&0x800 else np.dtype('<u2'),count=last)
            for bi in range(nb):
                bt=p.u(p.off(f[1])+bi*12,3);n=bt[1]&0x7fff
                for j in range(n):
                    st0,c_=struct.unpack_from('<HH',p.b,p.off(bt[0])+j*4)
                    for t in range(c_-2):
                        a,b_,c2=st0+t,st0+t+1,st0+t+2
                        if ix is not None:a,b_,c2=int(ix[a]),int(ix[b_]),int(ix[c2])
                        if a!=b_ and b_!=c2 and a!=c2:tris.append((a,b_,c2) if t&1==0 else (b_,a,c2));tm.append(mats[bi])
            q['tris']=np.array(tris,dtype=np.int64).reshape(-1,3);q['tmat']=np.array(tm)
            if f[3] and vt&0x1800:
                ni=max(1,len(m['insts']))
                q['cbytes']=np.frombuffer(p.b,dtype=np.uint8,count=cnt*ni,offset=p.off(f[3])).reshape(ni,cnt)
            out.append(q)
        m['slots']=out;return out
    def palette(s):
        """256 RGB565 at root+40 +4096"""
        p=s.p;a=p.u(0x80+40)[0]
        return np.frombuffer(p.b,dtype=np.dtype('<u2'),count=256,offset=p.off(a)+4096)
class MC3:
    def __init__(s,path):
        p=s.p=P(path);s.models={};ns=p.u(0x94)[0];so=p.off(p.u(0x98)[0])
        for i in range(ns):
            a,nn,b,mm,c=p.u(so+i*20,5)
            for kind,(cnt,base,sz) in enumerate([(nn,b,28),(mm,c,0x60)]):
                for k in range(cnt):
                    o=p.off(base)+k*sz;v=p.u(o,7);mo=p.off(v[4])
                    if not p.isp(p.u(mo+0xc)[0]):continue
                    nm=p.cstr(p.off(p.u(mo+0xc)[0]))
                    m=s.models.get(nm)
                    if m is None:
                        m=s.models[nm]=dict(kind=kind,mo=mo,ctr=np.array(p.f(mo+0x2c,3)),flags=[],insts=[],slots=None)
                    m['flags'].append(v[3])
                    if kind==1:
                        m['insts'].append((p.u(o+0x1c)[0],np.array(p.f(o+0x44,3))))
    def slots(s,nm):
        m=s.models[nm]
        if m['slots'] is not None:return m['slots']
        p=s.p;out=[]
        for kk,k in enumerate(p.u(m['mo']+0x3c,5)):
            if not k or not p.isp(k):continue
            g=p.off(k);h=p.u(g,14);st=h[1]>>24;nb=h[2]&0xffff;nc=h[2]>>16
            mats=struct.unpack_from('<%dH'%nb,p.b,p.off(h[3]))
            vb=p.off(h[6]);phys=p.u(vb+4)[0];vo=p.off(phys|0x80000000)
            ib=p.off(h[7])
            spans=[];tris=[];tm=[]
            for bi in range(nb):
                bd=p.off(h[4])+bi*24
                sp=p.off(p.u(bd)[0])
                st0,cnt=struct.unpack_from('<HH',p.b,sp);spans.append((st0,cnt))
            total=max(a+b for a,b in spans)
            ix=np.frombuffer(p.b,dtype=np.dtype('<u2'),count=total,offset=ib)
            nv=int(ix.max())+1 if total else 0
            for bi,(st0,cnt) in enumerate(spans):
                for t in range(cnt-2):
                    a,b_,c2=int(ix[st0+t]),int(ix[st0+t+1]),int(ix[st0+t+2])
                    if a!=b_ and b_!=c2 and a!=c2:tris.append((a,b_,c2) if t&1==0 else (b_,a,c2));tm.append(mats[bi])
            vv=np.frombuffer(p.b,dtype=np.dtype('<f4'),count=nv*st//4,offset=vo).reshape(nv,st//4)
            q=dict(slot=kk,g=g,st=st,nb=nb,nc=nc,mats=mats,spans=spans,h=h,nv=nv,pos=vv[:,:3].astype(np.float64)+m['ctr'])
            if nc==0:
                c=np.frombuffer(p.b,dtype=np.dtype('<u4'),count=nv*st//4,offset=vo).reshape(nv,st//4)[:,3]
                q['col']=np.stack([(c>>16)&255,(c>>8)&255,c&255,c>>24],1).astype(np.float32)
            else:
                ptrs=p.u(p.off(h[5]),nc);q['cptr']=[]
                for k2 in ptrs:
                    o2=p.off(k2);ph=p.u(o2+4)[0];q['cptr'].append(p.off(ph|0x80000000))
            q['tris']=np.array(tris,dtype=np.int64).reshape(-1,3);q['tmat']=np.array(tm)
            out.append(q)
        m['slots']=out;return out
    def cols(s,q,inst=0):
        if q['nc']==0:return q['col']
        c=np.frombuffer(s.p.b,dtype=np.dtype('<u4'),count=q['nv'],offset=q['cptr'][inst])
        return np.stack([(c>>16)&255,(c>>8)&255,c&255,c>>24],1).astype(np.float32)
def rgb565(c):
    c=np.asarray(c,dtype=np.int64)
    return np.stack([(c&31)*255/31,((c>>5)&63)*255/63,((c>>11)&31)*255/31],1).astype(np.float32)
def to565(c):
    c=np.clip(np.rint(np.asarray(c,dtype=np.float64)),0,255).astype(np.int64)
    return (((c[...,0]*31+127)//255)|(((c[...,1]*63+127)//255)<<5)|(((c[...,2]*31+127)//255)<<11)).astype(np.uint16)
def closest(P,A,B,C):
    # P n x3; A,B,C m x3 -> dist2 n x m, bary (Ericson regions, by masks applied in order of priority)
    ab=B-A;ac=C-A
    ap=P[:,None,:]-A[None]
    d1=(ab*ap).sum(2);d2=(ac*ap).sum(2)
    bp=ap-ab[None];d3=(ab*bp).sum(2);d4=(ac*bp).sum(2)
    cp=ap-ac[None];d5=(ab*cp).sum(2);d6=(ac*cp).sum(2)
    vc=d1*d4-d3*d2;vb=d5*d2-d1*d6;va=d3*d6-d5*d4
    den=va+vb+vc;den=np.where(np.abs(den)<1e-12,1e-12,den)
    v=vb/den;w=vc/den
    with np.errstate(divide='ignore',invalid='ignore'):
        m=(va<=0)&((d4-d3)>=0)&((d5-d6)>=0);t=np.nan_to_num((d4-d3)/((d4-d3)+(d5-d6)));v=np.where(m,1-t,v);w=np.where(m,t,w)
        m=(vb<=0)&(d2>=0)&(d6<=0);t=np.nan_to_num(d2/(d2-d6));v=np.where(m,0,v);w=np.where(m,t,w)
        m=(vc<=0)&(d1>=0)&(d3<=0);t=np.nan_to_num(d1/(d1-d3));v=np.where(m,t,v);w=np.where(m,0,w)
    m=(d6>=0)&(d5<=d6);v=np.where(m,0,v);w=np.where(m,1,w)
    m=(d3>=0)&(d4<=d3);v=np.where(m,1,v);w=np.where(m,0,w)
    m=(d1<=0)&(d2<=0);v=np.where(m,0,v);w=np.where(m,0,w)
    Q=A[None]+v[...,None]*ab[None]+w[...,None]*ac[None]
    return ((P[:,None,:]-Q)**2).sum(2),1-v-w,v,w
def vnormals(pos,tris):
    n=np.zeros_like(pos,dtype=np.float64)
    if len(tris):
        f=np.cross(pos[tris[:,1]]-pos[tris[:,0]],pos[tris[:,2]]-pos[tris[:,0]])
        for k in range(3):np.add.at(n,tris[:,k],f)
    l=np.linalg.norm(n,axis=1,keepdims=True);l[l==0]=1
    return n/l
def fnormals(pos,tris):
    f=np.cross(pos[tris[:,1]]-pos[tris[:,0]],pos[tris[:,2]]-pos[tris[:,0]]);l=np.linalg.norm(f,axis=1,keepdims=True);l[l==0]=1
    return f/l
def match(rpos,rnrm,tpos,ttris,tn,w=1.0,chunk=128):
    N=len(rpos);out_t=np.zeros(N,int);out_b=np.zeros((N,3));out_d=np.zeros(N)
    A,B,C=tpos[ttris[:,0]],tpos[ttris[:,1]],tpos[ttris[:,2]]
    for i in range(0,N,chunk):
        Q=rpos[i:i+chunk];d2,u,v,z=closest(Q,A,B,C)
        sc=np.sqrt(d2)+w*(1-rnrm[i:i+chunk]@tn.T)
        j=sc.argmin(1);r=np.arange(len(Q))
        out_t[i:i+chunk]=j;out_b[i:i+chunk]=np.stack([u[r,j],v[r,j],z[r,j]],1);out_d[i:i+chunk]=np.sqrt(d2[r,j])
    return out_t,out_b,out_d
