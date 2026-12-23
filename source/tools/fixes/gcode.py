# code.py: every piece of script in the game, and every condition
import db,struct,re,pickle
from sc import CMD
OPN={v[2]-0x1000:(k,v[4]) for k,v in ((v[0],v) for v in CMD.values()) for v in [v]} if False else {}
for k,v in CMD.items(): OPN.setdefault(v[2]-0x1000,(v[0],v[4]))
CMP=['==','!=','>','>=','<','<=']
class Cond:
    __slots__=('op','fl','val','glob','fn','a','b','run','ref','raw','r')
    def __init__(s,r,v):
        s.r=r; s.raw=v; t=v[0]; s.op=t>>5; s.fl=t&31
        s.glob=None; s.val=struct.unpack_from('<f',v,4)[0]
        if s.fl&4: s.glob=r.ref(v,4)
        s.fn=struct.unpack_from('<H',v,8)[0]; s.a,s.b=struct.unpack_from('<II',v,12)
        s.run=struct.unpack_from('<I',v,20)[0] if len(v)>=24 else 0
        s.ref=r.ref(v,24) if len(v)>=28 else 0
        if s.fl&2 and s.run==0: s.run=1
    def name(s): return OPN.get(s.fn,('?%d'%s.fn,[]))[0]
    def par(s):
        ps=OPN.get(s.fn,('',[]))[1]; o=[]
        for i,x in enumerate((s.a,s.b)):
            if i<len(ps):
                ty=ps[i][1]
                if ty in(1,2,5,8,10,18,22,23,28,32,41,51,52,55): o.append(str(x))
                else:
                    g=db.mapid(s.r.f,x); w=db.W(g) if g else None
                    o.append((w.ed or '%s:%08x'%(w.ty,w.id)) if w else ('0' if not g else '!%08x'%g))
        return ' '.join(o)
    def __str__(s):
        run=['','T:','R:','C:','L:'][s.run] if s.run<5 else '?'
        if s.run==2: w=db.W(s.ref); run=(w.ed or '%08x'%s.ref)+'.' if w else 'ref?%08x.'%s.ref
        return '%s%s %s %s %s%s'%(run,s.name(),s.par(),CMP[s.op] if s.op<6 else '?',('%g'%s.val if s.glob is None else (db.W(s.glob).ed if db.W(s.glob) else '?')),' OR' if s.fl&1 else '')
def conds(r): return [Cond(r,v) for t,v in r.S if t=='CTDA']
def pieces(r):
    """(label, source, code, refs) of each script within a record"""
    out=[]; cur=None; stage=None
    for t,v in r.S:
        if t=='INDX' and r.ty=='QUST': stage=struct.unpack_from('<h',v)[0]
        elif t=='ITXT' : stage='item '+v.split(b'\0')[0].decode('cp1252','replace')[:40]
        elif t=='SCHR': cur=[stage,None,None,[],v]; out.append(cur)
        elif cur is not None:
            if t=='SCDA': cur[2]=v
            elif t=='SCTX': cur[1]=v.split(b'\0')[0].decode('cp1252','replace')
            elif t=='SCRO': cur[3].append(('f',0x14 if struct.unpack('<I',v)[0]&0xffffff==0x14 else r.ref(v)))
            elif t=='SCRV': cur[3].append(('v',struct.unpack('<I',v)[0]))
    return out
def topic(r): return db.W(r.par)
