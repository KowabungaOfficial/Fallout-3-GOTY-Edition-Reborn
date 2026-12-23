from nav import *
N=load(); by={n.r.id:n for n in N}
# (c) inside one mesh: border edges with the same two corners (by place, 0.6 apart) that know nothing of each other
def key(p): return tuple(np.round(p*1).astype(int))
inner=[]; 
for n in N:
    d=collections.defaultdict(list)
    for k in range(len(n.T)):
        f=int(n.F[k])
        for j in range(3):
            if n.E[k,j]<0 and not f>>j&1:
                a,b=n.V[n.T[k,j]],n.V[n.T[k,(j+1)%3]]
                if np.linalg.norm(a-b)<1: continue
                d[tuple(sorted((key(a),key(b))))].append((k,j))
    for e,l in d.items():
        if len(l)>1: inner.append((n,e,l))
print('inner cracks: same edge, no link',len(inner),'meshes',len({x[0].r.id for x in inner}))
print(collections.Counter(len(l) for n,e,l in inner))
for n,e,l in inner[:12]: print('%08x cell %08x %s'%(n.r.id,n.cell,db.G[n.cell][-1].ed),e,l,[hex(int(n.F[k])) for k,j in l])
# (b) between meshes of the same outdoors or room
g=collections.defaultdict(list)
for n in N:
    w=n.world or n.cell
    for k in range(len(n.T)):
        f=int(n.F[k])
        for j in range(3):
            if n.E[k,j]<0 and not f>>j&1:
                a,b=n.V[n.T[k,j]],n.V[n.T[k,(j+1)%3]]
                g[(w,tuple(sorted((key(a),key(b)))))].append((n,k,j))
out=[(w,e,l) for (w,e),l in g.items() if len({x[0].r.id for x in l})>1]
print('between two meshes, same edge, no link',len(out)); 
for w,e,l in out[:12]: print(db.G[w][-1].ed,e,[(hex(x[0].r.id),x[1],x[2]) for x in l])
# nearly the same edge along the borders of outdoor squares
near=collections.defaultdict(list)
for n in N:
    if not n.world: continue
    for k in range(len(n.T)):
        f=int(n.F[k])
        for j in range(3):
            if n.E[k,j]<0 and not f>>j&1:
                a,b=n.V[n.T[k,j]],n.V[n.T[k,(j+1)%3]]
                for ax in(0,1):
                    q=round(float(a[ax])/4096)*4096
                    if abs(a[ax]-q)<8 and abs(b[ax]-q)<8 and abs(a[1-ax]-b[1-ax])>16:
                        near[(n.world,ax,int(q))].append((min(a[1-ax],b[1-ax]),max(a[1-ax],b[1-ax]),float(a[2]+b[2])/2,n,k,j))
pairs=[]
for q,l in near.items():
    l.sort(key=lambda x:x[0])
    for i,x in enumerate(l):
        for y in l[i+1:]:
            if y[0]>=x[1]: break
            if y[3] is x[3]: continue
            ov=min(x[1],y[1])-y[0]
            if ov>24 and abs(x[2]-y[2])<60: pairs.append((ov,q,x,y))
print('along the borders of outdoor squares: two open edges face each other',len(pairs)); 
c=collections.Counter(db.G[p[1][0]][-1].ed for p in pairs); print(c.most_common(12))
for ov,q,x,y in sorted(pairs,key=lambda p:-p[0])[:10]: print(round(ov),q,[round(v) for v in x[:3]],hex(x[3].r.id),x[4],[round(v) for v in y[:3]],hex(y[3].r.id),y[4])
import pickle
pickle.dump(([(n.r.id,e,l) for n,e,l in inner],[(w,e,[(x[0].r.id,x[1],x[2]) for x in l]) for w,e,l in out],[(ov,q,x[:3]+(x[3].r.id,x[4],x[5]),y[:3]+(y[3].r.id,y[4],y[5])) for ov,q,x,y in pairs]),open('nav4.pkl','wb'))
