import holes; from holes import *
import pickle
holes.FRONT=1
NVL=None
BYC=collections.defaultdict(list)
def job(c):
    try:
        r=cell_holes(c,BYC[c],5000,90,7)
        return c,(r and (r[0],[(tuple(map(float,e)),tuple(map(float,d)),tuple(map(float,o))) for e,d,o in r[1][:4000]],len(r[1])))
    except Exception as e: return c,repr(e)
def main():
    for n in navload():
        if not n.world: NV[n.cell].append(n)
    by=BYC
    for i,v in REFS.items():
        if v[3]==0: by[v[2]].append(i)
    cs=[c for c in sorted(NV,key=lambda c:-len(by[c])) if c in by]
    t=time.time(); R={}
    with mp.Pool(2,maxtasksperchild=20) as Q:
        for k,(c,r) in enumerate(Q.imap_unordered(job,cs,chunksize=2)):
            R[c]=r
            if k%50==49: pickle.dump(R,open('holes.pkl','wb'))
            if k%50==0: print(k,len(cs),round(time.time()-t),flush=True)
    pickle.dump(R,open('holes.pkl','wb')); print('done',time.time()-t)
main()
