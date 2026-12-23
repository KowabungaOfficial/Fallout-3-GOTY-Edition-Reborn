import sys; sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/../fixes')
import db,struct,numpy as np,collections,math
class Nav:
    __slots__=('r','cell','V','T','E','F','ext','doors','world')
    def __init__(s,r):
        s.r=r; d=r.get('DATA'); s.cell=r.ref(d); v=r.get('NVVX') or b''; s.V=np.frombuffer(v,'<f4').reshape(-1,3)
        t=np.frombuffer(r.get('NVTR') or b'',[('v','<u2',3),('e','<i2',3),('f','<u4')]); s.T=t['v'].astype(int); s.E=t['e'].astype(int); s.F=t['f']
        x=r.get('NVEX') or b''; s.ext=[(struct.unpack_from('<I',x,i)[0],r.ref(x,i+4),struct.unpack_from('<H',x,i+8)[0]) for i in range(0,len(x),10)]
        x=r.get('NVDP') or b''; s.doors=[(r.ref(x,i),struct.unpack_from('<H',x,i+4)[0],struct.unpack_from('<H',x,i+6)[0]) for i in range(0,len(x),8)]
        c=db.G.get(s.cell); s.world=c[-1].par if c else 0
def load(): return [Nav(r) for r in db.T['NAVM'] if not r.fl&0x20 and r.get('NVTR')]
if __name__=='__main__':
    N=load(); print(len(N),sum(len(n.T) for n in N),'triangles'); by={n.r.id:n for n in N}
    c=collections.Counter()
    for n in N:
        for k in range(len(n.T)):
            f=int(n.F[k])
            for b in range(32):
                if f>>b&1: c[b]+=1
    print('flag bits',sorted(c.items()))
    print('ext types',collections.Counter(e[0] for n in N for e in n.ext).most_common(5)); print('versions',collections.Counter(n.r.get('NVER') for n in N))
    # edges that name a neighbour: is it mutual, do they share the two corners
    bad=collections.Counter(); ex=collections.defaultdict(list)
    for n in N:
        T,E=n.T,n.E
        for k in range(len(T)):
            for j in range(3):
                q=E[k,j]; a,b=T[k,j],T[k,(j+1)%3]
                if q<0: bad['border']+=1; continue
                if int(n.F[k])>>j&1: bad['external']+=1; continue
                if q>=len(T): bad['out of range']+=1; ex['range'].append((n.r.id,k,j)); continue
                if k not in E[q]: bad['one-sided']+=1; ex['one'].append((n.r.id,k,j,q)); continue
                if not({a,b}<=set(T[q])): bad['no common edge']+=1; ex['nocommon'].append((n.r.id,k,j,q)); continue
                bad['fine']+=1
    print(bad); print({k:v[:4] for k,v in ex.items()})
