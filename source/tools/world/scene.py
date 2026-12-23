import sys; sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/../fixes'); sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import ctypes as C,numpy as np,pickle,struct,collections,math,time
import db
L=C.CDLL(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/librt3.so'); fp=C.POINTER(C.c_float); ip=C.POINTER(C.c_int)
L.below.restype=C.c_float; L.contacts.argtypes=[C.c_int,C.c_float,C.c_int,ip,C.c_int]; L.below.argtypes=[C.c_int,C.c_float,ip,C.c_int,C.c_int,ip]
F=lambda a:a.ctypes.data_as(fp); N=lambda a:a.ctypes.data_as(ip)
REFS=pickle.load(open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/refs.pkl','rb'))
GEO=pickle.load(open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/geo.pkl','rb'))
SOLID,LAND,SOFT=1,2,4      # masks: drawn solid; land; see-through or an effect
def rot(rx,ry,rz):
    cx,sx,cy,sy,cz,sz=math.cos(rx),math.sin(rx),math.cos(ry),math.sin(ry),math.cos(rz),math.sin(rz)
    X=np.array([[1,0,0],[0,cx,sx],[0,-sx,cx]]); Y=np.array([[cy,0,-sy],[0,1,0],[sy,0,cy]]); Z=np.array([[cz,sz,0],[-sz,cz,0],[0,0,1]])
    return X@Y@Z if CONV==0 else Z@Y@X
CONV=0
_m={}
def model(path):
    """index of a model in the tracer, -1 if it draws nothing solid"""
    if path in _m: return _m[path]
    g=GEO.get(path); i=-1
    if g:
        V=[];T=[];n=0
        for v,t,alpha,dbl,eff,name in g:
            if eff or (alpha&1 and not alpha&0x200): continue      # effects and see-through pictures
            V.append(v);T.append(t+n);n+=len(v)
        if V:
            V=np.ascontiguousarray(np.concatenate(V),'f4'); T=np.ascontiguousarray(np.concatenate(T),'i4')
            ok=(T<n).all(1); T=np.ascontiguousarray(T[ok])
            if len(T): i=L.add_model(F(V),n,N(T),len(T))
    _m[path]=i; return i
_b={}
def basemodel(b):
    if b not in _b:
        r=db.G.get(b); p=r[-1].str('MODL').lower().lstrip('\\') if r else ''
        _b[b]=('meshes\\'+p if p else '',r[-1].ty if r else '?',r[-1].ed if r else '')
    return _b[b]
def mat(pos,sc):
    R=rot(*pos[3:])*sc; return np.array([R[0,0],R[0,1],R[0,2],pos[0],R[1,0],R[1,1],R[1,2],pos[1],R[2,0],R[2,1],R[2,2],pos[2]],'f4')
def landmodel(h,x,y):
    g=np.arange(33)*128.0; X,Y=np.meshgrid(g+x*4096,g+y*4096); V=np.stack([X,Y,h],2).reshape(-1,3).astype('f4'); T=[]
    for j in range(32):
        for i in range(32):
            a=j*33+i; b=a+1; c=a+33; d=c+1
            T+=[(a,b,d),(a,d,c)] if (i+j)&1==0 else [(a,b,c),(b,d,c)]
    return np.ascontiguousarray(V),np.array(T,'i4')
def closest(o,d,tm,ex=None,mask=7):
    n=len(o); o=np.ascontiguousarray(o,'f4'); d=np.ascontiguousarray(d,'f4'); tm=np.ascontiguousarray(np.broadcast_to(np.asarray(tm,'f4'),n)); ot=np.zeros(n,'f4'); oi=np.zeros(n,'i4'); tr=np.zeros(n,'i4'); of=np.zeros(n,'i4')
    e=N(np.ascontiguousarray(ex,'i4')) if ex is not None else None
    L.closest(F(o),F(d),F(tm),e,mask,n,F(ot),N(oi),N(tr),N(of)); return ot,oi,tr,of
def contacts(i,tol,mask=3):
    o=np.zeros(400,'i4'); n=L.contacts(i,tol,mask,N(o),400); return o[:n].tolist()
def below(i,far,skip=(),mask=3):
    s=np.array(list(skip) or [-1],'i4'); w=np.zeros(1,'i4'); g=L.below(i,far,N(s),len(skip),mask,N(w)); return g,int(w[0])
