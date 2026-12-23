# holes.py: from where people can stand, which looks go out of the room into nothing
from floatfind import *
from nav import load as navload
NV=collections.defaultdict(list)
def facing_test(): pass
def cell_holes(c,ids,nd=1500,ne=60,seed=1):
    I=place(ids); 
    T=[]
    for n in NV.get(c,()): 
        C=(n.V[n.T[:,0]]+n.V[n.T[:,1]]+n.V[n.T[:,2]])/3; T.append(C)
    if not T or not I: return None
    T=np.concatenate(T); rng=np.random.default_rng(seed); E=T[rng.permutation(len(T))[:ne]].copy(); E[:,2]+=105
    # the eye has to stand on something and under something
    g=np.arange(nd); ph=np.arccos(1-2*(g+.5)/nd); th=np.pi*(1+5**.5)*g; D=np.stack([np.cos(th)*np.sin(ph),np.sin(th)*np.sin(ph),np.cos(ph)],1).astype('f4')
    esc=[]; tot=0
    for e in E:
        o=np.tile(e,(nd,1)).astype('f4'); d=D; alive=np.ones(nd,bool); far=np.full(nd,30000.0)
        # go through back sides: single-sided walls are not drawn from behind
        for step in range(6):
            t,i,tr,f=closest(o,d,far,None,SOLID)
            hit=i>=0; front=hit&(f==FRONT)
            out=alive&~hit; esc+= [(e,d[k],o[k]) for k in np.nonzero(out)[0]]; tot+=0
            alive&=hit&~front
            if not alive.any(): break
            o=np.where(alive[:,None],o+d*(t[:,None]+.05),o)
            far=np.where(alive,30000.0,0.0)
        tot+=nd
    return tot,esc
FRONT=1
if __name__=='__main__':
    for n in navload():
        if not n.world: NV[n.cell].append(n)
    by=collections.defaultdict(list)
    for i,v in REFS.items():
        if v[3]==0: by[v[2]].append(i)
    # which side is the front: straight down from the eye the floor must be drawn
    for FRONT in(0,1):
        r=[]
        for c in sorted(NV,key=lambda c:-len(by[c]))[200:212]:
            x=cell_holes(c,by[c],400,20); r.append((db.G[c][-1].ed,x and round(100*len(x[1])/x[0],2)))
        print(FRONT,r)
