# nifgeo.py: what a model draws, as triangles in its own space, and its collision, from the game's archives
import struct,zlib,pickle,sys,numpy as np
sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/../fixes')
def head(b):
    p=b.index(b'\n')+1; ver,=struct.unpack_from('<I',b,p); p+=5; uv,nb,uv2=struct.unpack_from('<III',b,p); p+=12
    for _ in range(3): p+=1+b[p]
    nt,=struct.unpack_from('<H',b,p); p+=2; T=[]
    for _ in range(nt): l,=struct.unpack_from('<I',b,p); T.append(b[p+4:p+4+l].decode('latin1')); p+=4+l
    ix=struct.unpack_from('<%dH'%nb,b,p); p+=2*nb; sz=struct.unpack_from('<%dI'%nb,b,p); p+=4*nb
    ns,ml=struct.unpack_from('<II',b,p); p+=8; S=[]
    for _ in range(ns): l,=struct.unpack_from('<I',b,p); S.append(b[p+4:p+4+l].decode('latin1')); p+=4+l
    ng,=struct.unpack_from('<I',b,p); p+=4+4*ng; o=[]
    for i,s in zip(ix,sz): o.append((T[i&0x7fff],p,s)); p+=s
    n,=struct.unpack_from('<I',b,p); roots=struct.unpack_from('<%di'%n,b,p+4)
    return ver,uv,uv2,S,o,roots
def av(b,p,uv2):
    nm,ne=struct.unpack_from('<iI',b,p); q=p+8+4*ne+4
    if uv2>26: fl,=struct.unpack_from('<I',b,q); q+=4
    else: fl,=struct.unpack_from('<H',b,q); q+=2
    v=struct.unpack_from('<13f',b,q); q+=52
    np_,=struct.unpack_from('<I',b,q); props=struct.unpack_from('<%di'%np_,b,q+4); q+=4+4*np_
    col,=struct.unpack_from('<i',b,q); q+=4
    return nm,fl,np.array(v[:3]),np.array(v[3:12]).reshape(3,3),v[12],props,col,q
def data(b,p,ty):
    q=p+4; n,=struct.unpack_from('<H',b,q); q+=4; hv=b[q]; q+=1; V=None
    if hv: V=np.frombuffer(b,'<f4',n*3,q).reshape(n,3); q+=12*n
    f,=struct.unpack_from('<H',b,q); q+=2; hn=b[q]; q+=1
    if hn: q+=12*n; q+=24*n if f&0x1000 else 0
    q+=16; hc=b[q]; q+=1
    if hc: q+=16*n
    if f&0xfff: q+=8*n
    q+=6; nt,=struct.unpack_from('<H',b,q); q+=2
    if ty=='NiTriShapeData':
        q+=4; ht=b[q]; q+=1
        T=np.frombuffer(b,'<u2',nt*3,q).reshape(nt,3) if ht else np.zeros((0,3),'<u2')
    else:
        ns,=struct.unpack_from('<H',b,q); q+=2; ln=struct.unpack_from('<%dH'%ns,b,q); q+=2*ns; hp=b[q]; q+=1; L=[]
        if hp:
            for l in ln:
                s=np.frombuffer(b,'<u2',l,q); q+=2*l
                if l>2:
                    t=np.stack([s[:-2],s[1:-1],s[2:]],1).copy(); t[1::2]=t[1::2][:,[1,0,2]]
                    L.append(t[(t[:,0]!=t[:,1])&(t[:,1]!=t[:,2])&(t[:,0]!=t[:,2])])
        T=np.concatenate(L) if L else np.zeros((0,3),'<u2')
    return V,T
def geometry(b):
    ver,uv,uv2,S,B,roots=head(b); out=[]; info=dict(bs=uv2)
    def walk(i,T,R,s,hid,mark,depth=0):
        if i<0 or i>=len(B) or depth>40: return
        ty,p,sz=B[i]
        if ty.startswith(('NiNode','BSFadeNode','BSLeafAnim','BSTreeNode','NiSwitchNode','NiLODNode','BSMultiBound','BSOrdered','NiBillboard','BSValue','BSRange','BSBlast','BSDamage','BSDebris','NiSortAdjust','NiBSAnimationNode')) or (ty.endswith('Node') and not ty.startswith('bhk')):
            nm,fl,t,r,sc,pr,col,q=av(b,p,uv2); nc,=struct.unpack_from('<I',b,q); ch=struct.unpack_from('<%di'%nc,b,q+4)
            name=S[nm] if 0<=nm<len(S) else ''
            if depth==0: t=np.zeros(3); r=np.eye(3); sc=1.0      # the game puts the place of the thing there instead
            T2=T+s*(R@t); R2=R@r; s2=s*sc; m2=mark or 'editormarker' in name.lower()
            if ty=='NiSwitchNode' and ch: ch=ch[:1]
            for c in ch: walk(c,T2,R2,s2,hid or fl&1,m2,depth+1)
        elif ty in('NiTriShape','NiTriStrips','BSSegmentedTriShape'):
            nm,fl,t,r,sc,pr,col,q=av(b,p,uv2); d,sk=struct.unpack_from('<ii',b,q); name=S[nm] if 0<=nm<len(S) else ''
            if d<0 or hid or fl&1 or mark or 'editormarker' in name.lower(): return
            V,Tr=data(b,B[d][1],B[d][0])
            if V is None or not len(Tr): return
            k=[B[x][0] for x in pr if 0<=x<len(B)]; alpha=0; dbl=0
            for x in pr:
                if 0<=x<len(B) and B[x][0]=='NiAlphaProperty': a,=struct.unpack_from('<H',b,B[x][1]+4+4+4*struct.unpack_from('<I',b,B[x][1]+4)[0]+4); alpha=a
                if 0<=x<len(B) and B[x][0]=='NiStencilProperty': dbl=1
            W=(V@(R@r).T.astype('f4'))*np.float32(s*sc)+(T+s*(R@t)).astype('f4')
            eff=any(x in('BSShaderNoLightingProperty','TileShaderProperty','SkyShaderProperty','WaterShaderProperty') for x in k)
            out.append((W.astype('f4'),Tr.astype('i4'),alpha,dbl,eff,name))
    for r in roots: walk(r,np.zeros(3),np.eye(3),1.0,0,False)
    return out,info
class Store:
    def __init__(s):
        import bsa
        s.F=bsa.load(); s.use,R=pickle.load(open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/want.pkl','rb')); s.R=[]; pos=0
        for a,o,n in R: s.R.append((a,o,n,pos)); pos+=n
        s.fh=[]; import os; at=0; i=0
        while os.path.exists(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/mesh%d.bin'%i):
            p=__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/mesh%d.bin'%i; n=os.path.getsize(p); s.fh.append((at,n,open(p,'rb'))); at+=n; i+=1
        assert at==pos,(at,pos)
    def raw(s,at,n):
        o=b''
        for a,l,f in s.fh:
            if at<a+l and at+n>a: x=max(at,a); f.seek(x-a); o+=f.read(min(at+n,a+l)-x)
        return o
    def get(s,m):
        a,sz,o,fl=s.F[m]; comp=bool(fl&4)^bool(sz&0x40000000); sz&=0x3fffffff
        for ra,ro,rn,pos in s.R:
            if ra==a and ro<=o and o+sz<=ro+rn: d=s.raw(pos+o-ro,sz); break
        else: raise KeyError(m)
        if fl&0x100: d=d[1+d[0]:]
        return zlib.decompress(d[4:]) if comp else d
if __name__=='__main__':
    import multiprocessing as mp,collections,time
    def job(ms):
        st=Store(); r=[]
        for m in ms:
            try: r.append((m,)+geometry(st.get(m)))
            except Exception as e: r.append((m,repr(e)[:120],None))
        return r
    st=Store(); L=sorted(st.use); t=time.time()
    with mp.Pool(2) as P: res=[x for y in P.imap_unordered(job,[L[i:i+100] for i in range(0,len(L),100)]) for x in y]
    bad=[(m,g) for m,g,i in res if i is None]; print(len(res),'models',len(bad),'not read',time.time()-t); print(collections.Counter(g for m,g in bad).most_common(10),bad[:5])
    G={}
    for m,g,i in res:
        if i is None: continue
        G[m]=g
    pickle.dump(G,open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/geo.pkl','wb'),protocol=4)
    print(sum(len(g) for g in G.values()),'shapes',sum(len(x[1]) for g in G.values() for x in g),'triangles', sum(1 for g in G.values() if not g),'empty',[m for m,g in G.items() if not g][:30])
