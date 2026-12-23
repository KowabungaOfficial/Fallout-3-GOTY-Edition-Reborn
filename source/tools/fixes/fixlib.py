# fixlib.py: how a fix is written down. Each function names the record, what is wrong now (checked) and what it becomes.
import db,struct,re,zlib,collections
from gcode import *
from sc import Comp,Err,vars_of,script_of,AVI,CMD
import sc
NEW={}            # (file, record id) -> changed list of [type, bytes]
ADDED={}          # conditions put in front so far
FLAGS={}          # (file, record id) -> new header flags
LOG=[]            # (group, text)
CUR=['','']; CNT=collections.Counter()
class Bad(Exception): pass
def R(x):
    if isinstance(x,int): r=db.W(x)
    else: r=db.E(x) or (db.W(int(x,16)) if re.match(r'^[0-9a-fA-F]{6,8}$',x) else None)
    if r is None: raise Bad('no record '+str(x))
    return r
def group(n): CUR[0]=n
def fix(t): CUR[1]=t; LOG.append((CUR[0],t))
def vers(r): return db.G[r.id]
def S(r):
    k=(r.f,r.id)
    if k not in NEW: NEW[k]=[[t,v] for t,v in r.S]
    return NEW[k]
def each(x,fn):
    """runs fn on every version of the record (the add-ons repeat some); the last one has to fit"""
    r=R(x); L=vers(r); ok=0
    for i,v in enumerate(L):
        try: fn(v); ok+=1
        except Bad:
            if v is L[-1]: raise
    CNT[r.ty]+=1
    return ok
def nth(s,t,n): 
    k=[i for i,x in enumerate(s) if x[0]==t]
    if n>=len(k): raise Bad('no %s %d'%(t,n))
    return k[n]
def raw(x,t,off,old,new,n=0):
    def f(r):
        s=S(r); i=nth(s,t,n); v=s[i][1]
        if v[off:off+len(old)]!=old: raise Bad('%r: %s has %s, not %s'%(r,t,v[off:off+len(old)].hex(),old.hex()))
        s[i][1]=v[:off]+new+v[off+len(old):]
    each(x,f)
def num(x,t,off,fmt,old,new,n=0): 
    raw(x,t,off,struct.pack('<'+fmt,old),struct.pack('<'+fmt,new),n)
def text(x,t,old,new,n=None,whole=False):
    """replaces a piece of text; without n it has to be found exactly once in all fields of that kind"""
    o=old.encode('cp1252'); w=new.encode('cp1252')
    def f(r):
        s=S(r); k=[i for i,q in enumerate(s) if q[0]==t and (q[1].split(b'\0')[0]==o if whole else o in q[1])]
        if n is not None: k=k[n:n+1]
        if len(k)!=1 or (not whole and s[k[0]][1].count(o)!=1): raise Bad('%r: "%s" found %d times'%(r,old,sum(s[i][1].count(o) for i in k)))
        s[k[0]][1]=s[k[0]][1].replace(o,w,1)
    each(x,f)
def sub(x,t,new,n=0,old=None):
    def f(r):
        s=S(r); i=nth(s,t,n)
        if old is not None and s[i][1]!=old: raise Bad('%r %s differs'%(r,t))
        s[i][1]=new
    each(x,f)
def fid(r,g):
    """a global id as the file of record r writes it"""
    if g==0: return 0
    if g>>24==0: return g
    if g>>24!=r.f: raise Bad('%r cannot name %08x'%(r,g))
    m=1  # each add-on has one master
    return m<<24|(g&0xffffff)
def flags(x,set=0,clear=0):
    def f(r):
        o=FLAGS.get((r.f,r.id),r.fl)
        if o&set or o&clear!=clear: raise Bad('%r flags %x'%(r,o))
        FLAGS[(r.f,r.id)]=(o|set)&~clear; S(r)
    each(x,f)
OPS2={o:i for i,o in enumerate(CMP)}
def mkcond(r,txt,like=None):
    t=txt.split(); fl=0
    if t[-1]=='OR': fl|=1; t=t[:-1]
    h=t[0]; run=0; ref=0
    if h.startswith('T:'): run=1; h=h[2:]
    elif h.startswith('C:'): run=3; h=h[2:]
    elif '.' in h: a,h=h.split('.'); run=2; ref=fid(r,0x14 if a.lower()=='player' else R(a).id)
    c=CMD.get(h.lower())
    if not c: raise Bad('condition '+h)
    op=OPS2[t[-2]]; v=t[-1]; ps=t[1:-2]; pv=[]
    q=None
    for i,(p,ty) in enumerate(zip(ps,[z[1] for z in c[4]])):
        if re.match(r'^-?\d+$',p) and ty in(5,22): pv.append(int(p)&0xffffffff); continue
        if ty==22:
            vs=vars_of(script_of(q))
            if p.lower() not in vs: raise Bad('variable '+p)
            pv.append(vs[p.lower()][0])
        elif ty==5: pv.append(AVI[p.lower()])
        elif re.match(r'^-?\d+$',p): pv.append(int(p)&0xffffffff)
        else:
            q=None if p.lower()=='player' else R(p); 
            pv.append(7 if (p.lower()=='player' and ty in(21,25,3)) else 0x14 if p.lower()=='player' else fid(r,q.id))
    pv+= [0]*(2-len(pv))
    if re.match(r'^-?[\d.]+$',v): vb=struct.pack('<f',float(v))
    else: fl|=4; vb=struct.pack('<I',fid(r,R(v).id))
    return bytes([op<<5|fl,0,0,0])+vb+struct.pack('<HHIIII',c[2]-0x1000,0,pv[0],pv[1],run,ref)
def _cfind(r,s,txt,n):
    k=[i for i,q in enumerate(s) if q[0]=='CTDA' and str(Cond(r,q[1]))==txt]
    if n is not None: k=k[n:n+1]
    if len(k)!=1: raise Bad('%r: condition "%s" found %d times: %s'%(r,txt,len(k),[str(Cond(r,q[1])) for q in s if q[0]=='CTDA']))
    return k[0]
def cond(x,old,new,n=None):
    """changes, removes (new=None) or - with old=None - adds a condition"""
    def f(r):
        s=S(r)
        if old is None:
            # in front: behind the last one they could join its "or"
            k=[i for i,q in enumerate(s) if q[0]=='CTDA']
            if not k: raise Bad('%r has no conditions; use cfirst'%r)
            n0=ADDED.get((r.f,r.id),0); s.insert(k[0]+n0,['CTDA',mkcond(r,new)]); ADDED[(r.f,r.id)]=n0+1; return
        i=_cfind(r,s,old,n)
        if new is None: del s[i]
        else: s[i][1]=mkcond(r,new)
    each(x,f)
def cfirst(x,new,before=('NAM1','TRDT','TCLT','SCHR','NEXT','TCLF','SNDD')):
    """the first condition of an answer that has none, or one more in front of the others"""
    def f(r):
        s=S(r); k=[i for i,q in enumerate(s) if q[0]=='CTDA']
        i=k[0] if k else next(i for i,q in enumerate(s) if q[0] in('SCHR','CTDA','SNAM'))
        s.insert(i,['CTDA',mkcond(r,new)])
    each(x,f)
def dflag(x,set=0,clear=0):
    """the switches of an answer: 1 goodbye, 2 random, 4 say once, 32 last of the random ones, 256 once a day"""
    def f(r):
        s=S(r); i=nth(s,'DATA',0); v=s[i][1]
        if len(v)<4: v=v[:2]+(v[2:3] or b'\0')+b'\0'
        o=struct.unpack_from('<H',v,2)[0]; n=(o|set)&~clear
        if o==n: raise Bad('%r switches are %x already'%(r,o))
        s[i][1]=v[:2]+struct.pack('<H',n)
    each(x,f)
def anyof(*ids):
    """answers for the same moment, of which only the first could be heard: one of them at random"""
    import dead
    for k,i in enumerate(ids):
        o=dead.fl(R(i)); last=k==len(ids)-1; want=(o|2|(32 if last else 0))&~(0 if last else 32)
        if o!=want: dflag(i,set=want&~o,clear=o&~want)
def _recompile(r,s,a,src,full):
    """writes the script that starts at field a (SCHR) anew from its source"""
    e=a+1
    while e<len(s) and s[e][0] in('SCDA','SCTX','SLSD','SCVR','SCRO','SCRV'): e+=1
    blk=s[a+1:e]; c=Comp(); c.old={}; idx=None
    for t,v in blk:
        if t=='SCRO': i=struct.unpack('<I',v)[0]; c.refs.append(('f',0x14 if i&0xffffff==0x14 else db.mapid(r.f,i)))
        elif t=='SCRV': c.refs.append(('v',struct.unpack('<I',v)[0]))
        elif t=='SLSD': idx,fl=struct.unpack_from('<I',v)[0],v[16]
        elif t=='SCVR': c.old[v.split(b'\0')[0].decode('latin1').lower()]=(idx,fl&1); 
    if not full: c.v=dict(c.old)
    nr=len(c.refs)
    try: code=c.compile(src,full)
    except Err as x: raise Bad('%r: %s'%(r,x))
    out=[['SCDA',code],['SCTX',src.encode('cp1252')]]
    lv=[q for q in blk if q[0] in('SLSD','SCVR')]
    names=set(c.old); mx=max([i for i,f in c.old.values()]+[0])
    for n,w in c.vl:
        if n.lower() not in names:
            i=c.v[n.lower()][0]; mx=max(mx,i)
            lv+= [['SLSD',struct.pack('<I12xB7x',i,1 if w in('short','int','long') else 0)],['SCVR',n.encode()+b'\0']]
    rf=[q for q in blk if q[0] in('SCRO','SCRV')]
    for k,v in c.refs[nr:]: rf.append(['SCRO' if k=='f' else 'SCRV',struct.pack('<I',(0x14 if v==0x14 else fid(r,v)) if k=='f' else v)])
    h=s[a][1]; nv=sum(1 for q in lv if q[0]=='SCVR')
    hv=struct.unpack_from('<I',h,12)[0]
    if len(c.vl) and any(n.lower() not in names for n,w in c.vl): hv=max(hv,mx)
    s[a][1]=h[:4]+struct.pack('<III',len(rf),len(code),hv)+h[16:]
    s[a+1:e]=out+lv+rf
def script(x,*ch,piece=None,strict=True):
    """edits a script by its source: pairs (old lines, new lines). piece: which script of the record (stage number for quests)"""
    def f(r):
        s=S(r); k=[i for i,q in enumerate(s) if q[0]=='SCHR']; stage=None; lab=[]
        for i,q in enumerate(s):
            if q[0]=='INDX' and r.ty=='QUST': stage=struct.unpack_from('<h',q[1])[0]; no=0
            if q[0]=='SCHR': lab.append((stage,i))
        pairs=list(ch) if ch and isinstance(ch[0],(tuple,list)) else [ch]
        cand=lab if piece is None else [l for j,l in enumerate(lab) if (l[0]==piece if r.ty=='QUST' else j==piece)]
        def srcof(i):
            j=i+1
            while j<len(s) and s[j][0] in('SCDA','SCTX','SLSD','SCVR','SCRO','SCRV'):
                if s[j][0]=='SCTX': return s[j][1].split(b'\0')[0].decode('cp1252')
                j+=1
            return ''
        hit=[]
        for st,i in cand:
            t=srcof(i).replace('\r\n','\n')
            if all(p[0]=='' or t.count(p[0])==(p[2] if len(p)>2 else 1) for p in pairs): hit.append((i,t))
        if len(hit)!=1: raise Bad('%r: source found %d times (%s)'%(r,len(hit),[srcof(i).replace('\r\n','\n').count(pairs[0][0]) for st,i in cand]))
        i,t=hit[0]
        for o,n in [p[:2] for p in pairs]: t=(t.rstrip('\n')+'\n'+n if t.strip() else n) if o=='' else t.replace(o,n)
        _recompile(r,s,i,t.replace('\n','\r\n'),r.ty=='SCPT')
    each(x,f)
def pos(x,to,rot=None,frm=None):
    def f(r):
        s=S(r); i=nth(s,'DATA',0); v=list(struct.unpack('<6f',s[i][1]))
        if frm and any(abs(a-b)>1 for a,b in zip(v,frm)): raise Bad('%r stands at %s'%(r,v))
        for k in range(3):
            if to[k] is not None: v[k]=to[k]
        if rot: v[3:]=[a if a is not None else b for a,b in zip(rot,v[3:])]
        s[i][1]=struct.pack('<6f',*v)
    each(x,f)
TXT=('FULL','DESC','NAM1','RNAM','CNAM','NNAM','ITXT','TNAM','NAM0','ONAM','SHRT')
def t(x,old,new):
    """a slip in a text, in whatever field it is"""
    r=R(x); o=old.encode('cp1252')
    F=sorted({k for k,v in r.S if k in TXT and o in v})
    if len(F)!=1: raise Bad('%r: "%s" in fields %s'%(r,old,F))
    text(x,F[0],old,new)
def target(q,obj,ref,*cs):
    """an objective gets a marker: ref is where it points, cs the conditions"""
    def f(r):
        s=S(r); i=next((k for k,x in enumerate(s) if x[0]=='QOBJ' and struct.unpack('<i',x[1])[0]==obj),None)
        if i is None: raise Bad('%r no objective %d'%(r,obj))
        k=i+1
        while k<len(s) and s[k][0] in('NNAM','QSTA','CTDA'): k+=1
        g=R(ref).id
        if any(x[0]=='QSTA' and r.ref(x[1])==g for x in s[i:k]): raise Bad('%r %d has that marker'%(r,obj))
        s[k:k]=[['QSTA',struct.pack('<II',fid(r,g),0)]]+[['CTDA',mkcond(r,c)] for c in cs]
    each(q,f)
def perktab(x,tab,*cs,replace=False,n=0):
    """the n-th effect of a perk gets the conditions cs, asked of tab (0 owner, 1 weapon, 2 target); replace drops the old ones"""
    def f(r):
        s=S(r); k=[i for i,q in enumerate(s) if q[0]=='PRKE'][n]; e=next(i for i in range(k,len(s)) if s[i][0]=='PRKF')
        if replace: s[k:e]=[q for q in s[k:e] if q[0] not in('PRKC','CTDA')]
        d=next(i for i in range(k,len(s)) if s[i][0]=='DATA')
        s[d+1:d+1]=[['PRKC',bytes([tab])]]+[['CTDA',mkcond(r,c)] for c in cs]
    each(x,f)
def member(x,*items):
    """adds items to a list"""
    def f(r):
        s=S(r); have={r.ref(v) for t,v in s if t=='LNAM'}
        for i in items:
            g=R(i).id
            if g in have: raise Bad('%s is in %r already'%(i,r))
            s.append(['LNAM',struct.pack('<I',fid(r,g))])
    each(x,f)
def link(x,t,new,after=None):
    """a field that names another record: changed, or added behind the field named after"""
    def f(r):
        s=S(r); v=struct.pack('<I',fid(r,R(new).id)); k=[i for i,q in enumerate(s) if q[0]==t]
        if k: s[k[0]][1]=v
        else: s.insert(nth(s,after,0)+1,[t,v])
    each(x,f)
def like(x,other,*types):
    """the fields of these kinds are taken over from the other version of the same answer"""
    o=R(other); T=types or ('TCLT',)
    def f(r):
        s=S(r)
        for t in T:
            have=[r.ref(v) for a,v in s if a==t]; add=[r and v for a,v in o.S if a==t and o.ref(v) not in have]
            if not add: raise Bad('%r has all %s of %r'%(r,t,o))
            k=[i for i,q in enumerate(s) if q[0]==t]
            i=k[-1]+1 if k else next(i for i,q in enumerate(s) if q[0] in('TCLF','SCHR'))
            s[i:i]=[[t,v] for v in add]
    each(x,f)

# ---- land and walking paths
import json,os
def last(i): return db.G[i][-1]
def world(n): return json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'fixes','world',n)))
def land(i,points):
    """points of a square of land: [row, column, height now, height then, normal]"""
    r=last(i); s=S(r); k=nth(s,'VHGT',0); v=s[k][1]; off,=struct.unpack_from('<f',v); d=[x-256 if x>127 else x for x in v[4:4+1089]]; h=[[0]*33 for _ in range(33)]; c0=0
    for a in range(33):
        c0+=d[33*a]; c=c0
        for b in range(33):
            if b: c+=d[33*a+b]
            h[a][b]=c
    m=nth(s,'VNML',0); n=bytearray(s[m][1])
    for a,b,was,now,*nn in points:
        if abs((h[a][b]+off)*8-was)>1: raise Bad('%r: height %d %d is %g, not %g'%(r,a,b,(h[a][b]+off)*8,was))
        h[a][b]=round(now/8-off)
        if nn: n[3*(33*a+b):3*(33*a+b)+3]=struct.pack('<3b',*nn)
    o=[]
    for a in range(33):
        for b in range(33): o.append(h[a][b]-(h[a][b-1] if b else h[a-1][0] if a else 0))
    if max(map(abs,o))>127: raise Bad('%r: too steep'%r)
    s[k][1]=v[:4]+struct.pack('<1089b',*o)+v[4+1089:]; s[m][1]=bytes(n); CNT['LAND']+=1
def rawid(f,g):
    """a form's number as file f writes it"""
    if g>>24==0: return g
    if g>>24==f: return 0x1000000|(g&0xffffff)
    raise Bad('%08x cannot be named in %s'%(g,db.FILES[f]))
class Mesh:
    """a path mesh that is being changed"""
    all={}
    def __new__(c,i):
        if i in c.all: return c.all[i]
        m=object.__new__(c); c.all[i]=m; m.r=r=last(i); m.i=i; m.t=bytearray(r.get('NVTR')); m.x=bytearray(r.get('NVEX') or b''); m.d=bytearray(r.get('NVDP') or b''); m.to=set(); m.off=set(); m.doors=set(); return m
    def edge(m,k,j): return struct.unpack_from('<h',m.t,16*k+6+2*j)[0]
    def flags(m,k): return struct.unpack_from('<I',m.t,16*k+12)[0]
    def set(m,k,j,e,ext):
        struct.pack_into('<h',m.t,16*k+6+2*j,e); f=m.flags(k); struct.pack_into('<I',m.t,16*k+12,f|1<<j if ext else f&~(1<<j))
    def open(m,k,j): return m.edge(k,j)<0 and not m.flags(k)>>j&1
    def link(m,k,j,o,q):
        if not m.open(k,j): raise Bad('%r: edge %d of triangle %d is not open'%(m.r,j,k))
        n=len(m.x)//10; m.x+=struct.pack('<IIH',0,rawid(m.r.f,o),q); m.set(k,j,n,True); m.to.add(o)
    def door(m,k,d): m.d+=struct.pack('<IHH',rawid(m.r.f,d),k,0); struct.pack_into('<I',m.t,16*k+12,m.flags(k)|0x400); m.doors.add(d)
def paths_write():
    """puts the changed meshes back, and the new links into the table of connections"""
    tab={}
    for r in db.G[0x14b92]:
        for k,(t,v) in enumerate(r.S):
            if t=='NVCI': tab[r.ref(v)]=(r,k)
    for i,m in sorted(Mesh.all.items()):
        s=S(m.r); d=bytearray(s[nth(s,'DATA',0)][1]); s[nth(s,'NVTR',0)][1]=bytes(m.t); CNT['NAVM']+=1
        def put(t,v,after):
            k=[a for a,x in enumerate(s) if x[0]==t]
            if k: s[k[0]][1]=bytes(v)
            elif v: s.insert(max(a for a,x in enumerate(s) if x[0] in after)+1,[t,bytes(v)])
        put('NVDP',m.d,('NVTR','NVCA','NVVX','DATA')); put('NVEX',m.x,('NVTR','NVCA','NVDP','NVGD','DATA','NVVX'))
        struct.pack_into('<I',d,12,len(m.x)//10); struct.pack_into('<I',d,20,len(m.d)//8); s[nth(s,'DATA',0)][1]=bytes(d)
        if not(m.to or m.doors): continue
        r,k=tab[i]; t=S(r); v=t[k][1]; L=[]; o=4
        for _ in range(3): n,=struct.unpack_from('<I',v,o); L.append(list(struct.unpack_from('<%dI'%n,v,o+4))); o+=4+4*n
        for g in sorted(m.to):
            g=rawid(r.f,g)
            if g not in L[0]: L[0].append(g)
        for g in sorted(m.doors):
            g=rawid(r.f,g)
            if g not in L[2]: L[2].append(g)
        t[k][1]=v[:4]+b''.join(struct.pack('<I%dI'%len(l),len(l),*l) for l in L)
def shift(i,dz):
    """puts a placed thing up or down"""
    r=last(i); s=S(r); k=nth(s,'DATA',0); v=s[k][1]; z,=struct.unpack_from('<f',v,8); s[k][1]=v[:8]+struct.pack('<f',z+dz)+v[12:]; CNT['REFR']+=1
