# db.py: every record of the six data files. G[id] = list of Rec in load order (the last one counts)
import struct,zlib,mmap,os,pickle,collections,sys
FILES=['Fallout3','Anchorage','ThePitt','BrokenSteel','PointLookout','Zeta']
P=os.path.join(os.environ.get('FALLOUT3','.'),'Data','%s.esm')      # FALLOUT3: the game's folder
_fh=[open(P%f,'rb') for f in FILES]
MM=[mmap.mmap(h.fileno(),0,access=mmap.ACCESS_READ) for h in _fh]
class Rec:
    __slots__=('f','o','size','fl','id','ty','par','raw_id','_s')
    def __init__(s,f,o,size,fl,id,ty,par,raw): s.f=f;s.o=o;s.size=size;s.fl=fl;s.id=id;s.ty=ty;s.par=par;s.raw_id=raw;s._s=None
    def data(s):
        b=MM[s.f][s.o+24:s.o+24+s.size]
        return zlib.decompress(b[4:]) if s.fl&0x40000 else b
    @property
    def S(s):
        if s._s is None:
            b=s.data(); L=[]; p=0; big=0
            while p+6<=len(b):
                t=b[p:p+4].decode('latin1'); l=b[p+4]|b[p+5]<<8
                if t=='XXXX': big=struct.unpack('<I',b[p+6:p+10])[0]; p+=10; continue
                if big: l=big; big=0
                L.append((t,b[p+6:p+6+l])); p+=6+l
            s._s=L
        return s._s
    def get(s,t,d=None): return next((v for k,v in s.S if k==t),d)
    def all(s,t): return [v for k,v in s.S if k==t]
    def str(s,t): v=s.get(t); return v.split(b'\0')[0].decode('cp1252','replace') if v else ''
    @property
    def ed(s): return s.str('EDID')
    @property
    def full(s): return s.str('FULL')
    def ref(s,v,o=0): return mapid(s.f,struct.unpack_from('<I',v,o)[0])
    def __repr__(s): return '<%s %08x %s%s>'%(s.ty,s.id,s.ed,' '+FILES[s.f] if s.f else '')
def mapid(f,i):
    t=i>>24
    if f==0 or i==0 : return i&0xffffff
    return (i&0xffffff) if t==0 else (f<<24|i&0xffffff)
def _scan():
    G=collections.defaultdict(list); T=collections.defaultdict(list)
    for f,d in enumerate(MM):
        n=len(d); o=24+struct.unpack_from('<I',d,4)[0]; st=[]
        while o<n:
            while st and o>=st[-1][0]: st.pop()
            ty=d[o:o+4]
            if ty==b'GRUP':
                sz,lab,gt=struct.unpack_from('<I4si',d,o+4)
                st.append((o+sz,gt,lab)); o+=24; continue
            rs,fl,fid=struct.unpack_from('<III',d,o+4); g=mapid(f,fid)
            # parent: innermost group of kind 1 (world),6..10 (cell children), 7 (topic children)
            par=0
            for e,gt,lab in reversed(st):
                if gt in(1,6,7,8,9,10): par=mapid(f,struct.unpack('<I',lab)[0]); break
            r=(f,o,rs,fl,g,ty.decode(),par,fid); G[g].append(r)
            o+=24+rs
    return dict(G)
C=os.path.join(os.path.dirname(os.path.abspath(__file__)),'db.pkl')
if not os.path.exists(C): pickle.dump(_scan(),open(C,'wb'),protocol=4)
_g=pickle.load(open(C,'rb'))
G={k:[Rec(*x) for x in v] for k,v in _g.items()}; del _g
T=collections.defaultdict(list)
for k,v in G.items(): T[v[-1].ty].append(v[-1])
def W(i): v=G.get(i); return v[-1] if v else None
_E=None
def E(name):
    global _E
    if _E is None:
        _E={}
        for t in T:
            if t in('INFO','LAND','NAVM','NAVI'): continue
            for r in T[t]:
                e=r.ed
                if e: _E[e.lower()]=r
    return _E.get(name.lower())
