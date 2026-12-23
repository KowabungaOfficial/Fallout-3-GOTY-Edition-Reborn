import sys; sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/../fixes')
import db,struct,collections,numpy as np,pickle
def heights(r):
    v=r.get('VHGT')
    if not v: return None
    off=struct.unpack_from('<f',v)[0]; d=np.frombuffer(v,'<i1',33*33,4).reshape(33,33).astype(np.float64)
    h=np.zeros((33,33)); row=off
    c0=off+np.cumsum(d[:,0]); h[:,0]=c0
    h[:,1:]=c0[:,None]+np.cumsum(d[:,1:],axis=1)
    return h*8
CELL={}      # (world,x,y) -> cell record
for r in db.T['CELL']:
    x=r.get('XCLC')
    if x: CELL[(r.par,)+struct.unpack_from('<ii',x)]=r
by=collections.defaultdict(list)
for l in db.T['LAND']: by[l.par].append(l)
LAND={}; H={}
for k,c in CELL.items():
    L=by.get(c.id,[])
    if len(L)>1: print('two lands',k,L)
    if L:
        LAND[k]=L[-1]; h=heights(L[-1])
        if h is not None: H[k]=h
if __name__=='__main__':
    print(len(CELL),len(LAND),len(H))
    w=collections.Counter(k[0] for k in H)
    for i,n in w.most_common():
        W=db.G[i][-1]; cells=sum(1 for k in CELL if k[0]==i); bad=[]
        for k in H:
            if k[0]!=i: continue
            for dx,dy in((1,0),(0,1)):
                q=(i,k[1]+dx,k[2]+dy)
                if q in H:
                    a,b=(H[k][:,32],H[q][:,0]) if dx else (H[k][32,:],H[q][0,:])
                    d=np.abs(a-b); m=d.max()
                    if m>0.5: bad.append((m,k[1:],'E' if dx else 'N',int((d>0.5).sum())))
        bad.sort(reverse=True)
        noland=[k[1:] for k in CELL if k[0]==i and k not in H]
        print('%08x %-28s cells %5d land %5d noheights %4d seams %4d'%(i,W.ed,cells,n,len(noland),len(bad)),[(round(b[0]),)+b[1:] for b in bad[:6]])
