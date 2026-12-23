import re,collections,struct
import db
from gcode import *
from show import nm,kids
def fl(r):
    d=r.get('DATA',b'\0'*4); return struct.unpack_from('<H',d,2)[0] if len(d)>=4 else d[2]
def groups(r):
    G=[];g=[]
    for c in conds(r):
        g.append((c.fn,c.a,c.b,c.op,c.val if c.glob is None else c.glob,c.run,c.ref))
        if not c.fl&1: G.append(frozenset(g)); g=[]
    if g: G.append(frozenset(g))
    return G
def implied(ga,B):
    """is the OR group ga true whenever all groups of B are"""
    for gb in B:
        if gb<=ga: return True
        if len(ga)==1 and len(gb)==1:
            a=next(iter(ga)); b=next(iter(gb))
            if a[:3]==b[:3] and a[5:]==b[5:] and isinstance(a[4],float) and isinstance(b[4],float):
                f={0:lambda x,y:x==y,1:lambda x,y:x!=y,2:lambda x,y:x>y,3:lambda x,y:x>=y,4:lambda x,y:x<y,5:lambda x,y:x<=y}
                av,bv=a[4],b[4]
                if b[3]==0 and f[a[3]](bv,av): return True
                if b[3] in(2,3) and a[3] in(2,3) and (bv>av or (bv==av and (a[3]==3 or b[3]==2))): return True
                if b[3] in(4,5) and a[3] in(4,5) and (bv<av or (bv==av and (a[3]==5 or b[3]==4))): return True
                if b[3]==2 and a[3]==1 and bv>=av: return True
                if b[3]==4 and a[3]==1 and bv<=av: return True
    return False
if __name__=='__main__':
    n=0
    for tp in db.T['DIAL']:
        K=[k for k in kids(tp.id) if not k.fl&0x20]
        G={k.id:groups(k) for k in K}
        for j,b in enumerate(K):
            if not b.all('NAM1') or not any(v.strip(b'\0 ') for v in b.all('NAM1')): continue
            for a in K[:j]:
                if fl(a)&(2|4|32|256): continue
                if a.get('QSTI')!=b.get('QSTI') : continue
                if all(implied(x,G[b.id]) for x in G[a.id]):
                    n+=1; print('%s [%s] %08x hides %08x "%s" / "%s"'%(tp.ed,nm(a.ref(a.get('QSTI'))),a.id,b.id,a.str('NAM1')[:50],b.str('NAM1')[:60])); break
    print(n)
