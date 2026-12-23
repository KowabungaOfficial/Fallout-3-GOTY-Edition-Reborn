# rest.py: how each kind of thing usually stands on what is below it, and how far the hanging ones could sink (what is drawn; what collides)
import ext; from ext import *
from cand import RAG,CLUT,load as cload
COL=pickle.load(open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/col.pkl','rb')); NOLAY={11,12,15,16,18,21,22,23,24,27}
_c={}
def cmodel(p):
    if p in _c: return _c[p]
    V=[];T=[];n=0
    for v,t,lay,mass,ms in COL.get(p) or []:
        if lay in NOLAY: continue
        V.append(v);T.append(t+n);n+=len(v)
    i=-1
    if V:
        V=np.ascontiguousarray(np.concatenate(V),'f4');T=np.ascontiguousarray(np.concatenate(T),'i4');i=L.add_model(F(V),len(V),N(T),len(T))
    _c[p]=i; return i
def dynamic(b):
    p=basemodel(b)[0]; return any(m>0 and ms not in(5,7) for v,t,l,m,ms in COL.get(p) or [])
def run(ids,lands,groups,bases,inside):
    """groups: lists of refs that hang; returns usual gaps per base, and for each group (drawn gap, collision gap)"""
    out={}; use=collections.defaultdict(list)
    for mode in('draw','col'):
        L.clear(); I=[]; at=collections.defaultdict(list)
        for h,x,y in lands:
            V,T=landmodel(h,x,y); L.add_inst(L.add_model(F(V),len(V),N(T),len(T)),F(np.array([1,0,0,0,0,1,0,0,0,0,1,0],'f4')),LAND); I.append(None)
        for i in ids:
            v=REFS[i]
            if v[0]!='REFR' or v[6]&0x20: continue
            p=basemodel(v[1])[0]
            if not p or p not in GEO: continue
            ms=[(model(p),SOLID),(soft(p),SOFT)] if mode=='draw' else [(cmodel(p),SOLID)]
            for m,k in ms:
                if m>=0: at[i].append(L.add_inst(m,F(mat(v[4],v[5])),k)); I.append(i)
        up=[]
        def lifted(i,h):
            v=REFS[i]; p=basemodel(v[1])[0]; m=model(p) if mode=='draw' else cmodel(p)
            if m<0: return -1
            q=list(v[4]); q[2]+=h; return L.add_inst(m,F(mat(q,v[5])),8)
        G=[[(lifted(i,12),i) for i in g] for g in groups]
        S=[]
        if mode=='draw':
            cnt=collections.Counter()
            for i in ids:
                b=REFS[i][1]
                if b in bases and i in at and inside(REFS[i][4]) and cnt[b]<25 and not REFS[i][6]&0x820: cnt[b]+=1; S.append((lifted(i,12),i,b))
        L.commit()
        for gi,g in enumerate(G):
            sk=[k for _,i in g for k in at[i]]; best=1e9; who=None
            for k,i in g:
                if k<0: continue
                d,w=below(k,min(best,2000),sk,7)
                if w>=0 and d<best: best,who=d,I[w] or 'land'
            out[gi,mode]=(None,None) if who is None else (best-12,who)
        for k,i,b in S:
            if k<0: continue
            d,w=below(k,300,at[i],7); use[b].append(d-12 if w>=0 else 300)
    return [(g,out[k,'draw'],out[k,'col']) for k,g in enumerate(groups)],dict(use)
if __name__=='__main__':
    C=[]
    for f in('float_in.pkl','float_ex.pkl'):
        for c,v in pickle.load(open(f,'rb')).items():
            for s,gap,who,lo,hi,up in v:
                if gap is None or not 2.5<gap<400 or any(REFS[i][1] in RAG for i in s) or any(REFS[i][6]&0x20 for i in s): continue
                C.append((c,s,gap,up))
    bases={REFS[i][1] for c,s,g,u in C for i in s}; print(len(C),'groups',len(bases),'kinds')
    byc=collections.defaultdict(list)
    for c,s,g,u in C: byc[c].append(s)
    inn=collections.defaultdict(list)
    for i,v in REFS.items():
        if v[3]==0: inn[v[2]].append(i)
    J=[('in',c) for c in inn]+[('ex',j[:3]) for j in jobs()]
    def job2(j):
        k,c=j
        try:
            if k=='in': return c,run(inn[c],(),byc.get(c,[]),bases,lambda p:True)
            w,x0,y0=c; ids=[i for x in range(x0-1,x0+B+1) for y in range(y0-1,y0+B+1) for i in W[w].get((x,y),())]
            for x in range(x0-4,x0+B+4):
                for y in range(y0-4,y0+B+4):
                    if not(x0-1<=x<=x0+B and y0-1<=y<=y0+B): ids+=[i for i in W[w].get((x,y),()) if big(REFS[i])]
            lands=[(land.H[(w,x,y)],x,y) for x in range(x0-1,x0+B+1) for y in range(y0-1,y0+B+1) if (w,x,y) in land.H]
            return c,run(ids,lands,byc.get(c,[]),bases,lambda p:x0*4096<=p[0]<(x0+B)*4096 and y0*4096<=p[1]<(y0+B)*4096)
        except Exception as e:
            import traceback; return c,traceback.format_exc()
    t=time.time(); R={}
    with mp.Pool(2,maxtasksperchild=12) as Q:
        for n,(c,r) in enumerate(Q.imap_unordered(job2,J,chunksize=1)):
            R[c]=r
            if n%100==0: print(n,len(J),round(time.time()-t),flush=True)
    pickle.dump(R,open('rest.pkl','wb')); print('done',time.time()-t,[v for v in R.values() if isinstance(v,str)][:2])
