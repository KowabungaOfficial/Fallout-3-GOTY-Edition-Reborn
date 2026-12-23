# ext.py: the same outdoors, block by block (4x4 cells and what stands around them)
from floatfind import *
sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/../fixes')
import land
W=collections.defaultdict(lambda: collections.defaultdict(list)); P=collections.defaultdict(list)
for i,v in REFS.items():
    if v[3] and v[0]=='REFR': W[v[3]][(math.floor(v[4][0]/4096),math.floor(v[4][1]/4096))].append(i)
B=4
def jobs(worlds=None):
    J=[]
    for w in W:
        if worlds and w not in worlds: continue
        for x,y in {(cx//B,cy//B) for cx,cy in W[w]}: J.append((w,x*B,y*B,sum(len(W[w].get((x*B+i,y*B+j),())) for i in range(B) for j in range(B))))
    J.sort(key=lambda j:-j[3]); return J
def job(j):
    w,x0,y0,n=j
    try:
        ids=[i for x in range(x0-1,x0+B+1) for y in range(y0-1,y0+B+1) for i in W[w].get((x,y),())]
        # big things from further away reach in
        for x in range(x0-4,x0+B+4):
            for y in range(y0-4,y0+B+4):
                if x0-1<=x<=x0+B and y0-1<=y<=y0+B: continue
                for i in W[w].get((x,y),()):
                    g=big(REFS[i]); 
                    if g: ids.append(i)
        lands=[(land.H[(w,x,y)],x,y) for x in range(x0-1,x0+B+1) for y in range(y0-1,y0+B+1) if (w,x,y) in land.H]
        ins=lambda p:x0*4096<=p[0]<(x0+B)*4096 and y0*4096<=p[1]<(y0+B)*4096
        return (w,x0,y0),analyse(ids,lands,2.0,ins)
    except Exception as e: return (w,x0,y0),repr(e)
_g={}
def big(v):
    p=basemodel(v[1])[0]
    if p not in _g:
        g=GEO.get(p); _g[p]=max([float(np.abs(a[0]).max()) for a in g if len(a[0])] or [0]) if g else 0
    return _g[p]*v[5]>2500
if __name__=='__main__':
    J=jobs(); print(len(J),'blocks',sum(j[3] for j in J)); t=time.time()
    with mp.Pool(2,maxtasksperchild=8) as Q: R=dict(Q.imap_unordered(job,J,chunksize=1))
    pickle.dump(R,open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/float_ex.pkl','wb')); print(len(R),'blocks',time.time()-t,'s; groups',sum(len(v) for v in R.values() if isinstance(v,list)),[v for v in R.values() if isinstance(v,str)][:3])
