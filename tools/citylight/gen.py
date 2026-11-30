"""python3 gen.py tokyo|la [cond...]: per-condition colour stream for the runtime table, plus fit stats."""
import sys;sys.path.insert(0,".")
from tmpl import *
import time,json
city=sys.argv[1]
ALL=['%s_%s'%(t,w) for t in ('dawn','dusk','midnight') for w in ('clear','cloudy','rainy')]
conds=sys.argv[2:] or ALL
ND=np.nan
if city=='tokyo':Mp=pickle.load(open('x/map_tokyo.pkl','rb'))
else:
    L=pickle.load(open('x/map_la2.pkl','rb'));Mp=L['M'];ENT=L['ENT'];NV=L['nv']
def key_of(p):
    h=2166136261
    for a in (20,0x54,0x70,0x74,0x78,0x84,0x8c,0xf0,0xf4,0xf8,0x100,0x104):h=((h^p.u(0x80+a)[0])*16777619)&0xffffffff
    return h
def lut_fit(X,Y):
    # per-channel curve (33 knots, medians of Y over X bins through a shared mean), then affine
    K=np.linspace(0,255,33);C=np.zeros((33,3));Z=np.zeros_like(X,dtype=np.float64)
    for c in range(3):
        idx=np.clip(np.rint(X[:,c]/255*32).astype(int),0,32)
        s=np.bincount(idx,Y[:,c],33);n=np.bincount(idx,minlength=33)
        m=np.where(n>0,s/np.maximum(n,1),np.nan);g=np.nonzero(n>0)[0]
        C[:,c]=np.interp(np.arange(33),g,m[g]) if len(g) else K
        Z[:,c]=np.interp(X[:,c],K,C[:,c])
    A=np.c_[Z,np.ones(len(Z))];M,_,_,_=np.linalg.lstsq(A,Y,rcond=None)
    return C,M
def lut_apply(F,X):
    C,M=F;K=np.linspace(0,255,33);Z=np.stack([np.interp(X[:,c],K,C[:,c]) for c in range(3)],1)
    return np.clip(np.c_[Z,np.ones(len(Z))]@M,0,255)
def kmeans(cols,w,k=256,it=14):
    # cols unique u x 3
    u=len(cols)
    if u<=k:return np.r_[cols,np.zeros((k-u,3))]
    # init: farthest-weighted sampling by sorted luminance quantiles plus the most common
    order=np.argsort(cols@np.array([.3,.59,.11]));cw=np.cumsum(w[order]);c=cols[order[np.searchsorted(cw,(np.arange(k)+.5)/k*cw[-1])]].astype(np.float64)
    for _ in range(it):
        lab=np.zeros(u,int)
        for i in range(0,u,4096):
            lab[i:i+4096]=((cols[i:i+4096,None]-c[None])**2).sum(2).argmin(1)
        s=np.zeros_like(c);n=np.bincount(lab,w,k)
        for d in range(3):s[:,d]=np.bincount(lab,w*cols[:,d],k)
        good=n>0;c[good]=s[good]/n[good][:,None]
        # move dead centres onto the worst colours
        if (~good).any():
            e=((cols-c[lab])**2).sum(1)*w;w2=np.argsort(-e)[:(~good).sum()];c[~good]=cols[w2]
    return c
def nearest565(c,pal):
    u,inv=np.unique(c,return_inverse=True);R=rgb565(u);lab=np.zeros(len(u),np.uint8)
    for i in range(0,len(u),4096):lab[i:i+4096]=((R[i:i+4096,None]-pal[None])**2).sum(2).argmin(1)
    return lab[inv]
report={}
for cond in conds:
    t0=time.time()
    r=Remix('x/r_%s_%s.psppck'%(city,cond));pal=rgb565(r.palette())
    T=(TMC3 if city=='tokyo' else TMC2)(cond)
    if city=='la':
        DB=np.full((NV,3),np.nan,np.float32);o=0;miss=0
        for name,n in ENT:
            c=T._cpv(name)
            if c is not None and len(c)==n:DB[o:o+n]=c[:,[2,1,0]]
            else:miss+=1
            o+=n
        print(cond,'cpv missing',miss,'of',len(ENT),flush=True)
    items=[]   # (nm, q, orig n x3 or ni x nv x3, tmpl same shape, ok mask same head)
    for nm,m in r.models.items():
        for q in r.slots(nm):
            if 'col565' in q:orig=rgb565(q['col565'])[None]
            elif 'cbytes' in q:orig=pal[q['cbytes']]
            else:continue
            shape=orig.shape;tm=np.zeros(shape,np.float32);ok=np.zeros(shape[:2],bool)
            e=Mp.get((nm,q['slot']))
            if e is not None:
                if city=='tokyo':
                    if 'col565' in q:rows=[(0,None)]
                    else:rows=[(i,(e['im'] or {}).get(i)) for i in range(shape[0])]
                    for row,inst in rows:
                        if 'cbytes' in q and inst is None:continue
                        C=[T.cols(nm,k,inst) for k in e['keys']]
                        if any(c is None for c in C):continue
                        C=np.concatenate(C)
                        tm[row]=(C[e['tv']]*e['b'][:,:,None]).sum(1);ok[row]=e['d']<0.5
                else:
                    R=e['rows']
                    if isinstance(R,dict):
                        if 'col565' in q:
                            A=[];D=[]
                            for idx,(tv,bb,dd) in R.items():
                                A.append((DB[tv]*bb[:,:,None]).sum(1));D.append(dd)
                                if len(A)>=32:break
                            tm[0]=np.nanmean(A,0);ok[0]=np.min(D,0)<0.5
                        else:
                            for idx,(tv,bb,dd) in R.items():
                                tm[idx]=(DB[tv]*bb[:,:,None]).sum(1);ok[idx]=dd<0.5
                    else:
                        tv,bb,dd=R[0];tm[0]=(DB[tv]*bb[:,:,None]).sum(1);ok[0]=dd<0.5
                    bad=np.isnan(tm).any(2);ok&=~bad;tm[bad]=0
            nrm=vnormals(q['pos'],q['tris']) if 'pos' in q and len(q.get('tris',[])) else np.zeros((shape[1],3))
            items.append((nm,q,orig,tm,ok,nrm))
    # fit
    def cls(q,up):
        return q['slot']*2+up
    S=collections.defaultdict(lambda:[[],[]]);SG=[[],[]]
    for nm,q,orig,tm,ok,nrm in items:
        up=(np.abs(nrm[:,1])>0.7).astype(int)
        for b in (0,1):
            mk=ok&(up==b)[None]
            if mk.any():
                S[cls(q,b)][0].append(orig[mk]);S[cls(q,b)][1].append(tm[mk])
                SG[0].append(orig[mk]);SG[1].append(tm[mk])
    X=np.concatenate(SG[0]);Y=np.concatenate(SG[1])
    G=lut_fit(X,Y);Fi={k:lut_fit(np.concatenate(v[0]),np.concatenate(v[1])) for k,v in S.items() if sum(map(len,v[0]))>200}
    n_tot=sum(o.shape[0]*o.shape[1] for _,_,o,_,_,_ in items);n_ok=len(X)
    e0=np.abs(X-Y).mean();eg=np.abs(lut_apply(G,X)-Y).mean()
    eb=0;nn=0
    for k,F in Fi.items():
        a=np.concatenate(S[k][0]);b=np.concatenate(S[k][1]);eb+=np.abs(lut_apply(F,a)-b).sum();nn+=b.size
    eb/=max(nn,1)
    # final colours
    finals=[];instcols=[]
    for nm,q,orig,tm,ok,nrm in items:
        up=(np.abs(nrm[:,1])>0.7).astype(int);f=tm.copy()
        if (~ok).any():
            for b in (0,1):
                mk=(~ok)&(up==b)[None]
                if mk.any():
                    F=Fi.get(cls(q,b),G);f[mk]=lut_apply(F,orig[mk].reshape(-1,3).astype(np.float64))
        c=to565(f);finals.append(c)
        if 'cbytes' in q:instcols.append(c.ravel())
    # palette for the instances
    if instcols:
        ic=np.concatenate(instcols);u,cnt=np.unique(ic,return_counts=True);P2=kmeans(rgb565(u).astype(np.float64),cnt.astype(np.float64))
    else:P2=pal.copy();u=np.array([0])
    pal565=to565(P2)
    P3=rgb565(pal565)
    out=[pal565.astype('<u2').tobytes()];ei=0;en=0
    for (nm,q,orig,tm,ok,nrm),c in zip(items,finals):
        if 'cbytes' in q:
            b=nearest565(c.ravel(),P3);out.append(b.astype(np.uint8).tobytes())
            ei+=np.abs(P3[b]-rgb565(c.ravel())).sum();en+=c.size*3
        else:out.append(c.astype('<u2').tobytes())
    raw=b''.join(out);co=zlib.compressobj(9,zlib.DEFLATED,-15);z=co.compress(raw)+co.flush()
    open('x/out_%s_%s.bin'%(city,cond),'wb').write(z)
    key=key_of(r.p)
    rep=dict(key='%08x'%key,raw=len(raw),z=len(z),verts=n_tot,matched=n_ok,mae_orig=float(e0),mae_fit_global=float(eg),mae_fit_bucket=float(eb),pal_err=float(ei/max(en,1)),uniq_inst=len(u),mean_orig=X.mean(0).round(1).tolist(),mean_tmpl=Y.mean(0).round(1).tolist(),corr=float(np.corrcoef(X.ravel(),Y.ravel())[0,1]),t=time.time()-t0)
    report[cond]=rep;print(cond,json.dumps(rep),flush=True)
    del r,T,items,finals
json.dump(report,open('x/report_%s.json'%city,'w'),indent=0)
