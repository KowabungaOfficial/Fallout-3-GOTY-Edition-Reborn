# nifcol.py: the collision shapes of a model as triangles, in the model's space
from nifgeo import *
import collections
S7=6.999125
def quat(x,y,z,w): return np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],[2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],[2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])
def boxmesh(d,c=0):
    V=np.array([[x,y,z] for x in(-1,1) for y in(-1,1) for z in(-1,1)],'f8')*d; T=np.array([[0,1,3],[0,3,2],[4,6,7],[4,7,5],[0,4,5],[0,5,1],[2,3,7],[2,7,6],[0,2,6],[0,6,4],[1,5,7],[1,7,3]]); return V,T
def ball(c,r):
    from math import pi
    V=[[0,0,1],[0,0,-1]]; n=8; T=[]
    for a in(.25,.5,.75):
        for k in range(n): V.append([np.sin(a*pi)*np.cos(2*pi*k/n),np.sin(a*pi)*np.sin(2*pi*k/n),np.cos(a*pi)])
    for k in range(n):
        q=(k+1)%n; T+=[[0,2+k,2+q],[1,2+2*n+q,2+2*n+k]]
        for l in(0,1): a,b,c2,d=2+l*n+k,2+l*n+q,2+(l+1)*n+k,2+(l+1)*n+q; T+=[[a,c2,d],[a,d,b]]
    return np.array(V)*r+c,np.array(T)
def hull(P):
    from scipy.spatial import ConvexHull
    try: h=ConvexHull(P); return P,h.simplices.astype(int)
    except Exception: return None
def shape(b,B,i,depth=0):
    """list of (V,T) in havok units"""
    if i<0 or i>=len(B) or depth>12: return []
    ty,p,sz=B[i]; u=lambda o:struct.unpack_from('<I',b,p+o)[0]; s=lambda o:struct.unpack_from('<i',b,p+o)[0]; f=lambda o,n:np.array(struct.unpack_from('<%df'%n,b,p+o))
    if ty=='bhkMoppBvTreeShape': return shape(b,B,s(0),depth+1)
    if ty=='bhkPackedNiTriStripsShape':
        sc=f(16,3); d=s(52)
        if d<0: return []
        q=B[d][1]; n,=struct.unpack_from('<I',b,q); t=np.frombuffer(b,'<u2',n*4,q+4).reshape(n,4)[:,:3].astype(int); q+=4+8*n; m,=struct.unpack_from('<I',b,q); c=b[q+4]; q+=5
        if c: return []
        V=np.frombuffer(b,'<f4',3*m,q).reshape(m,3).astype('f8'); return [(V*sc,t)]
    if ty=='bhkConvexVerticesShape':
        r=f(4,1)[0]; n=u(32); V=np.frombuffer(b,'<f4',4*n,p+36).reshape(n,4)[:,:3].astype('f8'); h=hull(V); return [h] if h else []
    if ty=='bhkBoxShape': return [boxmesh(f(16,3))]
    if ty=='bhkSphereShape': return [ball(np.zeros(3),f(4,1)[0])]
    if ty=='bhkCapsuleShape':
        a=f(16,3);r=f(28,1)[0];c=f(32,3); A,_=ball(a,r);C_,_=ball(c,r); h=hull(np.concatenate([A,C_])); return [h] if h else []
    if ty in('bhkListShape','bhkConvexListShape'):
        n=u(0); return [x for k in range(n) for x in shape(b,B,s(4+4*k),depth+1)]
    if ty in('bhkTransformShape','bhkConvexTransformShape'):
        M=f(20,16).reshape(4,4); R=M[:3,:3].T; t=M[3,:3]      # columns first
        return [(V@R.T+t,T) for V,T in shape(b,B,s(0),depth+1)]
    if ty=='bhkNiTriStripsShape':
        sc=f(32,3); n=u(48); o=[]
        for k in range(n):
            d=s(52+4*k)
            if d>=0:
                V,T=data(b,B[d][1],B[d][0])
                if V is not None and len(T): o.append((V.astype('f8')/S7,T.astype(int)))
        return o
    MISS[ty]+=1; return []
MISS=collections.Counter()
def collision(b):
    ver,uv,uv2,S,B,roots=head(b); out=[]
    def walk(i,T,R,s,depth=0):
        if i<0 or i>=len(B) or depth>40: return
        ty,p,sz=B[i]; node=ty.startswith(('NiNode','BSFadeNode','NiSwitchNode','NiLODNode','BS','NiBillboard','NiSortAdjust','NiBSAnimationNode')) and not ty.startswith(('BSShader','BSBound'))or (ty.endswith('Node') and not ty.startswith('bhk'))
        if not node and ty not in('NiTriShape','NiTriStrips','BSSegmentedTriShape'): return
        nm,fl,t,r,sc,pr,col,q=av(b,p,uv2)
        if depth==0: t=np.zeros(3); r=np.eye(3); sc=1.0
        T2=T+s*(R@t); R2=R@r; s2=s*sc
        if 0<=col<len(B) and B[col][0] in('bhkCollisionObject','bhkBlendCollisionObject','bhkSPCollisionObject','bhkPCollisionObject'):
            body,=struct.unpack_from('<i',b,B[col][1]+6)
            if 0<=body<len(B) and B[body][0].startswith('bhkRigidBody'):
                bt,bp,bs=B[body]; sh,=struct.unpack_from('<i',b,bp); layer=b[bp+4]; tr=np.array(struct.unpack_from('<3f',b,bp+52)); qu=struct.unpack_from('<4f',b,bp+68); mass,=struct.unpack_from('<f',b,bp+180); ms=b[bp+212]
                Q=quat(*qu) if bt.endswith('T') else np.eye(3); tv=tr if bt.endswith('T') else np.zeros(3)
                for V,Tr in shape(b,B,sh): out.append((((V@Q.T+tv)*S7*s2@R2.T+T2).astype('f4'),np.asarray(Tr,'i4'),layer,mass,ms))
        if node and sz>=q-p+4:
            nc,=struct.unpack_from('<I',b,q)
            if nc<5000 and q+4+4*nc<=p+sz:
                for c in struct.unpack_from('<%di'%nc,b,q+4): walk(c,T2,R2,s2,depth+1)
    for r in roots: walk(r,np.zeros(3),np.eye(3),1.0)
    return out
if __name__=='__main__':
    import time
    st=Store(); C={}; t=time.time(); bad=[]
    for m in sorted(st.use):
        try: C[m]=collision(st.get(m))
        except Exception as e: bad.append((m,repr(e)[:80]))
    pickle.dump(C,open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/col.pkl','wb'),protocol=4); print(len(C),'models',len(bad),'bad',bad[:4],'without',sum(1 for v in C.values() if not v),MISS,time.time()-t)
    G=pickle.load(open('geo.pkl','rb')); k=[]
    for m in list(C)[::40]:
        if C[m] and G.get(m):
            a=np.concatenate([x[0] for x in C[m]]); g=np.concatenate([x[0] for x in G[m]]); k.append((m[7:50],np.round(a.min(0)-g.min(0),1).tolist(),np.round(a.max(0)-g.max(0),1).tolist(),C[m][0][2],round(float(C[m][0][3]),1),C[m][0][4]))
    for x in k[:45]: print(x)
