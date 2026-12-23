import holes; from holes import *
holes.FRONT=1
R=pickle.load(open('holes.pkl','rb')); BYC=collections.defaultdict(list)
for i,v in REFS.items():
    if v[3]==0: BYC[v[2]].append(i)
def through(o,d,n=6):
    """first surface that is drawn from this side: distance, instance"""
    N_=len(o); T=np.zeros(N_); al=np.ones(N_,bool); res=np.full(N_,1e9); who=np.full(N_,-1); p=o.copy(); far=np.full(N_,30000.)
    for s in range(n):
        t,i,tr,f=closest(p,d,far,None,SOLID); hit=i>=0; fr=hit&(f==1)&al; res[fr]=T[fr]+t[fr]; who[fr]=i[fr]; al&=hit&~fr
        if not al.any(): break
        p=np.where(al[:,None],p+d*(t[:,None]+.05),p); T=np.where(al,T+t+.05,T); far=np.where(al,30000.,0)
    return res,who
def job(c):
    r=R[c]
    if not r or isinstance(r,str) or not r[1]: return c,[]
    I=place(BYC[c]); E=r[1][:3000]; e=np.array([x[0] for x in E],'f8'); d=np.array([x[1] for x in E],'f8'); n=len(E)
    a=np.where(np.abs(d[:,[2]])<.9,[[0,0,1.]],[[1.,0,0]]); u=np.cross(d,a); u/=np.linalg.norm(u,axis=1,keepdims=True); v=np.cross(d,u); out=[]
    size=np.full(n,np.nan); dist=np.full(n,np.nan); near=np.full((n,8),-1)
    for ang in(.0015,.003,.006,.012,.025,.05,.1,.2):
        k=np.nonzero(np.isnan(size))[0]
        if not len(k): break
        cnt=np.zeros(len(k)); ds=[]; ws=[]
        for q in range(8):
            w=2*math.pi*q/8; dd=d[k]+ang*(math.cos(w)*u[k]+math.sin(w)*v[k]); dd/=np.linalg.norm(dd,axis=1,keepdims=True); t,wh=through(e[k],dd.astype('f4').astype('f8')); ds.append(np.where(t<1e8,t,np.nan)); ws.append(wh); cnt+=t<1e8
        ds=np.array(ds); ws=np.array(ws).T; ok=cnt>=7
        md=np.nanmedian(ds,axis=0) if len(ds) else None
        size[k[ok]]=ang; dist[k[ok]]=md[ok]; near[k[ok]]=ws[ok]
    ok=~np.isnan(size); P=e+d*dist[:,None]
    # what belongs together
    grp=[]; 
    for j in np.nonzero(ok)[0]:
        for g in grp:
            if np.linalg.norm(P[j]-g[0])<70: g[1].append(j); break
        else: grp.append([P[j],[j]])
    for p,l in grp:
        eyes={tuple(e[j]) for j in l}; sz=float(np.median(size[l]*dist[l]*2)); names=collections.Counter(I[w][0] for j in l for w in near[j] if w>=0)
        out.append((len(l),len(eyes),np.mean(P[l],0).round().tolist(),round(sz,1),float(np.median(dist[l])),[i for i,_ in names.most_common(4)]))
    out.sort(key=lambda x:-x[0]); return c,out
if __name__=='__main__':
    cs=[c for c,r in R.items() if r and not isinstance(r,str) and r[1] and r[2]/r[0]<.03]
    with mp.Pool(2,maxtasksperchild=20) as Q: Z=dict(Q.imap_unordered(job,cs,chunksize=2))
    pickle.dump(Z,open('holeloc.pkl','wb')); print(len(Z),sum(len(v) for v in Z.values()))
    L_=[(x,c) for c,v in Z.items() for x in v if x[0]>=3 and x[1]>=2]; print(len(L_)); L_.sort(key=lambda q:-q[0][0])
    for x,c in L_[:90]: print('%-26s %5d looks %2d places size %5.1f at %s dist %.0f'%(db.G[c][-1].ed[:26],x[0],x[1],x[3],x[2],x[4]),[basemodel(REFS[i][1])[2] for i in x[5]])
