# navfix.py: mistakes in the walking paths -> world_nav.json
#   inner: two triangles of one mesh lie edge to edge and don't know each other
#   links: links to triangles or meshes that don't exist (any more), links in one direction only
#   meshes: two meshes lie edge to edge and have no link (borders of outdoor squares, pieces in one room)
#   doors: load doors no path leads to, though it goes right up to them
from nav import *
import json,pickle
N=load(); by={n.r.id:n for n in N}
def pts(n,k,j): return n.V[n.T[k,j]],n.V[n.T[k,(j+1)%3]]
def opp(n,k,j): return n.V[n.T[k,(j+2)%3]]
def side(a,b,p): return (b[0]-a[0])*(p[1]-a[1])-(b[1]-a[1])*(p[0]-a[0])
def across(n,k,j,m,q,i):
    """the two triangles lie on different sides of the edge (seen from above)"""
    a,b=pts(n,k,j); s=side(a,b,opp(n,k,j)); t=side(a,b,opp(m,q,i)); return s*t<0
free=lambda n,k,j: n.E[k,j]<0 and not int(n.F[k])>>j&1
R=dict(inner=[],link=[],unlink=[],doors=[])
cnt=collections.Counter(); used=set()
inner,out,pairs=pickle.load(open('nav4.pkl','rb'))
for m,e,l in inner:
    n=by[m]
    if len(l)!=2: cnt['inner: more than two']+=1; continue
    (k,j),(q,i)=l
    if k==q: cnt['inner: same triangle']+=1; continue
    if not across(n,k,j,n,q,i): cnt['inner: folded over']+=1; continue
    R['inner'].append((m,k,j,q,i)); used|={(m,k,j),(m,q,i)}; cnt['inner']+=1
# broken links
def tri_at(o,a,b,skip=None):
    """the triangle of o with an edge on a-b"""
    best=(1e9,0,0); 
    for q in range(len(o.T)):
        for i in range(3):
            c,d=pts(o,q,i); z=min(max(np.linalg.norm(c-a),np.linalg.norm(d-b)),max(np.linalg.norm(c-b),np.linalg.norm(d-a)))
            if z<best[0]: best=(float(z),q,i)
    return best
for n in N:
    for k in range(len(n.T)):
        f=int(n.F[k])
        if not f&7: continue
        for j in range(3):
            if not f>>j&1: continue
            x=n.E[k,j]; ty,m,t=n.ext[x]
            if ty!=0: continue
            a,b=pts(n,k,j)
            if m not in by: cnt['link to a mesh that is not there']+=1; R['unlink'].append((n.r.id,k,j,int(x),'gone')); continue
            o=by[m]
            ok=t<len(o.T)
            if ok:
                back=[i for i in range(3) if int(o.F[t])>>i&1 and 0<=o.E[t,i]<len(o.ext) and o.ext[o.E[t,i]][1]==n.r.id and o.ext[o.E[t,i]][2]==k]
                if back: continue
            z,q,i=tri_at(o,a,b)
            cnt['bad link, right one %s'%('near' if z<8 else 'not found')]+=1
            R['unlink'].append((n.r.id,k,j,int(x),(m,q,i) if z<8 else 'gone',round(z)))
# meshes edge to edge
cand=[]
for w,e,l in out:
    l=[x for x in l if free(by[x[0]],x[1],x[2])]
    ms={x[0] for x in l}
    if len(ms)!=2 or len(l)!=2: cnt['meshes: not a pair']+=1; continue
    (m,k,j),(o,q,i)=l
    if not across(by[m],k,j,by[o],q,i): cnt['meshes: folded over']+=1; continue
    ln=float(np.linalg.norm(pts(by[m],k,j)[0]-pts(by[m],k,j)[1])); cand.append((1.0,ln,(m,k,j),(o,q,i),'same'))
for ov,q,x,y in pairs:
    m,k,j=x[3:6]; o,qq,i=y[3:6]; lx,ly=x[1]-x[0],y[1]-y[0]; r=ov/max(lx,ly)
    if not across(by[m],k,j,by[o],qq,i): cnt['border: same side']+=1; continue
    if r<.6: cnt['border: overlap under 60%']+=1; continue
    cand.append((r,ov,(m,k,j),(o,qq,i),'border'))
cand.sort(key=lambda c:(-c[0],-c[1]))
for r,ov,a,b,kind in cand:
    if a in used or b in used: cnt['taken already']+=1; continue
    used|={a,b}; R['link'].append((a,b,kind)); cnt['linked '+kind]+=1
print(cnt); 
w=collections.Counter(db.G[by[a[0]].world][-1].ed if by[a[0]].world else 'indoors' for a,b,k in R['link']); print('links by place',w.most_common(12))
print('meshes touched',len({m for a,b,k in R['link'] for m in(a[0],b[0])}|{x[0] for x in R['inner']}|{x[0] for x in R['unlink']}))
# how far from other links along the same border: does it open a way that was closed altogether?
con=collections.defaultdict(set)
for n in N:
    for t,m,q in n.ext: con[n.r.id].add(m)
new={tuple(sorted((a[0],b[0]))) for a,b,k in R['link']}; print('pairs of meshes',len(new),'that had no link at all',sum(1 for a,b in new if b not in con[a]))
json.dump(R,open('world_nav.json','w'),default=int)
