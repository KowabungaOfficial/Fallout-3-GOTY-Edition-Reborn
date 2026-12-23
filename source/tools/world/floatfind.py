# floatfind.py: groups of things that touch nothing that stands on the ground
import scene; from scene import *
import multiprocessing as mp,sys
scene.CONV=0
_s={}
def soft(path):
    if path in _s: return _s[path]
    g=GEO.get(path); i=-1; V=[];T=[];n=0
    for v,t,alpha,dbl,eff,name in g or []:
        if not (eff or (alpha&1 and not alpha&0x200)): continue
        V.append(v);T.append(t+n);n+=len(v)
    if V:
        V=np.ascontiguousarray(np.concatenate(V),'f4');T=np.ascontiguousarray(np.concatenate(T),'i4');T=np.ascontiguousarray(T[(T<n).all(1)])
        if len(T): i=L.add_model(F(V),n,N(T),len(T))
    _s[path]=i; return i
SKIP={'LIGH?'}
def place(ids,lands=()):
    """build the scene; returns list of (ref id or None, kind) for each instance"""
    L.clear(); I=[]
    for h,x,y in lands:
        V,T=landmodel(h,x,y); m=L.add_model(F(V),len(V),N(T),len(T)); L.add_inst(m,F(np.array([1,0,0,0,0,1,0,0,0,0,1,0],'f4')),LAND); I.append((None,'land'))
    for i in ids:
        v=REFS[i]
        if v[0]!='REFR' or v[6]&0x20: continue
        p,ty,ed=basemodel(v[1])
        if not p or p not in GEO: continue
        a=mat(v[4],v[5])
        m=model(p)
        if m>=0: L.add_inst(m,F(a),SOLID); I.append((i,'solid'))
        s=soft(p)
        if s>=0: L.add_inst(s,F(a),SOFT); I.append((i,'soft'))
    L.commit(); return I
def box(k):
    b=np.zeros(6,'f4'); L.inst_box(k,F(b)); return b
def analyse(ids,lands=(),tol=2.0,inside=None):
    I=place(ids,lands); n=len(I)
    if not n: return []
    par=list(range(n)); 
    def find(a):
        while par[a]!=a: par[a]=par[par[a]]; a=par[a]
        return a
    own={}
    for k,(i,t) in enumerate(I):
        if i is not None:
            if i in own: par[find(k)]=find(own[i])
            else: own[i]=k
    for k,(i,t) in enumerate(I):
        if i is None or t=='soft': continue
        for j in contacts(k,tol,7):
            a,b=find(k),find(j)
            if a!=b: par[a]=b
    G=collections.defaultdict(list)
    for k in range(n): G[find(k)].append(k)
    B=np.array([box(k) for k in range(n)]); out=[]
    for r,g in G.items():
        if any(I[k][1]=='land' for k in g): continue
        s=sorted({I[k][0] for k in g if I[k][1]=='solid'})
        if not s or len(s)>40: continue
        lo=B[g][:,:3].min(0); hi=B[g][:,3:].max(0)
        if (hi-lo).max()>1500: continue
        if inside and not any(inside(REFS[i][4]) for i in s): continue
        # what is below the group
        gap,who=1e9,-1
        for k in g:
            if I[k][1]!='solid': continue
            q,w=below(k,min(gap,3000),g,7)
            if w>=0 and q<gap: gap,who=q,w
        up,_,_,_=closest([[(lo[0]+hi[0])/2,(lo[1]+hi[1])/2,hi[2]+1]],[[0,0,1]],4000)
        out.append((s,float(gap) if who>=0 else None,I[who][0] if who>=0 and I[who][0] else ('land' if who>=0 else None),lo.tolist(),hi.tolist(),float(up[0])))
    return out
if __name__=='__main__':
    by=collections.defaultdict(list)
    for i,v in REFS.items():
        if v[3]==0: by[v[2]].append(i)
    def job(c):
        try: return c,analyse(by[c])
        except Exception as e: return c,repr(e)
    t=time.time(); cs=sorted(by,key=lambda c:-len(by[c]))
    cs=cs[int(sys.argv[1]):int(sys.argv[2])] if len(sys.argv)>2 else cs
    with mp.Pool(2,maxtasksperchild=60) as P: R=dict(P.imap_unordered(job,cs,chunksize=2))
    pickle.dump(R,open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/float_in.pkl','wb')); print(len(R),'cells',time.time()-t,'s; groups',sum(len(v) for v in R.values() if isinstance(v,list)),[v for v in R.values() if isinstance(v,str)][:3])
