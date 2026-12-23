# sunk.py: things to pick up that lie completely under the ground or the floor
from rest import *
PICK={'MISC','ALCH','AMMO','WEAP','ARMO','BOOK','NOTE','KEYM'}
def run2(ids,lands,inside):
    I=place(ids,lands); out=[]; at=collections.defaultdict(list)
    for k,(i,t) in enumerate(I):
        if i: at[i].append(k)
    for k,(i,t) in enumerate(I):
        if i is None or t!='solid': continue
        v=REFS[i]
        if basemodel(v[1])[1] not in PICK or v[6]&0x820 or not inside(v[4]): continue
        p=basemodel(v[1])[0]; V=np.concatenate([g[0] for g in GEO[p]]); V=V[::max(1,len(V)//40)]; M_=mat(v[4],v[5]).reshape(3,4); W_=(V@M_[:,:3].T+M_[:,3]).astype('f4'); n=len(W_)
        o,j,tr,f=closest(W_,np.tile([0,0,1.],(n,1)),400,np.full(n,k),SOLID|LAND)
        cov=(j>=0)&(f==0)
        if cov.mean()<1: continue
        who=collections.Counter(int(x) for x in j).most_common(1)[0][0]
        # nothing under it either that would make it a room below
        o2,j2,t2,f2=closest(W_,np.tile([0,0,-1.],(n,1)),400,np.full(n,k),SOLID|LAND); floor=((j2>=0)&(f2==1)).mean()
        out.append((i,float(o.min()),float(o.max()),(I[who][0] or 'land'),float(floor),float(o2[(j2>=0)&(f2==1)].min()) if floor else None))
    return out
if __name__=='__main__':
    inn=collections.defaultdict(list)
    for i,v in REFS.items():
        if v[3]==0: inn[v[2]].append(i)
    J=[('in',c) for c in inn]+[('ex',j[:3]) for j in jobs()]
    def job3(j):
        k,c=j
        try:
            if k=='in': return c,run2(inn[c],(),lambda p:True)
            w,x0,y0=c; ids=[i for x in range(x0-1,x0+B+1) for y in range(y0-1,y0+B+1) for i in W[w].get((x,y),())]
            lands=[(land.H[(w,x,y)],x,y) for x in range(x0-1,x0+B+1) for y in range(y0-1,y0+B+1) if (w,x,y) in land.H]
            return c,run2(ids,lands,lambda p:x0*4096<=p[0]<(x0+B)*4096 and y0*4096<=p[1]<(y0+B)*4096)
        except Exception as e:
            import traceback; return c,traceback.format_exc()
    t=time.time(); Z={}
    with mp.Pool(2,maxtasksperchild=12) as Q:
        for c,r in Q.imap_unordered(job3,J,chunksize=1): Z[c]=r
    pickle.dump(Z,open('sunk.pkl','wb')); print('done',time.time()-t,sum(len(v) for v in Z.values() if isinstance(v,list)),[v for v in Z.values() if isinstance(v,str)][:1])
