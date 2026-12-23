# trees.py: trees whose foot does not reach the ground
import ext; from ext import *
import json
def is_tree(b):
    k=basemodel(b); n=k[2]; return ('Tree' in n or k[1]=='TREE') and k[0] in GEO and not any(t in n for t in('DollTree','DOLL','Planter','Log','Stump','Branch','Xmas','Canopy','Root','LOD','Harold','Fallen','Pile','Swamp','Dukov','Vine','Head'))
FOOT={}
def foot(p):
    """the lowest part of the model: up to 40 of its corners, spread out"""
    if p in FOOT: return FOOT[p]
    V=np.concatenate([g[0] for g in GEO[p]]); lo=V[:,2].min(); h=V[:,2].max()-lo; A=np.unique(V[V[:,2]<lo+max(20,h*.04)].round(1),axis=0); c=np.median(A,0); K=[c*[1,1,0]+[0,0,lo]]
    d=np.full(len(A),1e9)
    for _ in range(min(39,len(A))): d=np.minimum(d,np.linalg.norm(A[:,:2]-K[-1][:2],axis=1)); K.append(A[int(d.argmax())])
    FOOT[p]=np.array(K); return FOOT[p]
def jobt(j):
    w,x0,y0,n=j; ids=[i for x in range(x0-1,x0+B+1) for y in range(y0-1,y0+B+1) for i in W[w].get((x,y),())]
    lands=[(land.H[(w,x,y)],x,y) for x in range(x0-1,x0+B+1) for y in range(y0-1,y0+B+1) if (w,x,y) in land.H]
    I=place(ids,lands); at=collections.defaultdict(list); out=[]
    for k,(i,t) in enumerate(I):
        if i: at[i].append(k)
        if i and is_tree(REFS[i][1]): L.set_mask(k,16)      # trees do not carry trees
    for i,ks in at.items():
        v=REFS[i]
        if not is_tree(v[1]) or v[6]&0x820 or not(x0*4096<=v[4][0]<(x0+B)*4096 and y0*4096<=v[4][1]<(y0+B)*4096): continue
        tilt=abs(math.sin(v[4][3]))+abs(math.sin(v[4][4]))
        if tilt>.5: continue
        K=foot(basemodel(v[1])[0]); M_=mat(v[4],v[5]).reshape(3,4); Q=K@M_[:,:3].T+M_[:,3]; o=Q.copy(); o[:,2]=Q[0,2]+60
        t,k,_,f=closest(o,np.tile([0,0,-1.],(len(o),1)),3000,None,SOLID|LAND|SOFT); ok=(k>=0)
        if ok.sum()<len(o)*.7 or (f[ok]==0).any(): continue      # nothing below, or inside a rock
        t2,k2,_,f2=closest(o,np.tile([0,0,1.],(len(o),1)),400,None,SOLID|LAND)      # under something
        if ((k2>=0)&(f2==0)).any(): continue
        g=(Q[:,2]-(o[:,2]-t))[ok]; wh=[I[int(q)][0] or 'land' for q in k[ok]]
        out.append((i,float(g.min()),float(np.median(g)),wh[int(g.argmin())]))
    return out
if __name__=='__main__':
    J=jobs(); t=time.time()
    with mp.Pool(2,maxtasksperchild=8) as Q: R=[x for r in Q.imap_unordered(jobt,J,chunksize=1) for x in r]
    pickle.dump(R,open('trees.pkl','wb')); g=np.array([r[1] for r in R]); print(len(R),'trees',time.time()-t,'gap',np.histogram(g,[-1e4,-20,-5,0,3,5,8,12,20,40,80,200,3000]))
