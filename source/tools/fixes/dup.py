# things that stand twice at exactly the same place
import db,struct,collections
def used():
    u=collections.Counter()
    for t in('SCPT','QUST','INFO','PACK','TERM','ACHR','REFR','ACRE','NAVM'):
        for r in db.T.get(t,[]):
            for k,v in r.S:
                if k in('SCRO','XLKR','XESP','XMRK','XLOC','XTEL','PLDT','PTDT','QSTA','XAPR','XPWR','XLTW','CTDA') and len(v)>=4:
                    for o in range(0,len(v)-3,4):
                        try: u[r.ref(v,o)]+=1
                        except: pass
    return u
def find(types):
    u=used(); g=collections.defaultdict(list); L={}
    for r in db.T['REFR']: L[r.id]=r
    for r in L.values():
        if r.fl&(0x20|0x800): continue
        d=r.get('DATA'); n=r.get('NAME')
        if d and n: g[(r.par,r.ref(n),tuple(round(x,1) for x in struct.unpack('<3f',d[:12])),tuple(round(x,2) for x in struct.unpack('<3f',d[12:24])),r.get('XSCL'))].append(r)
    out=[]
    for k,v in g.items():
        if len(v)<2: continue
        b=db.W(k[1])
        if b is None or b.ty not in types or b.get('SCRI'): continue
        plain=[r for r in v if not u[r.id] and not r.ed and not r.fl&0x400 and len(db.G[r.id])==1 and {t for t,_ in r.S}<={'NAME','DATA','XSCL','XEMI','XSED','XRDS'}]
        ex=lambda r:tuple(x for x in map(tuple,r.S) if x[0] not in('DATA','NAME'))
        keep=[r for r in v if r not in plain] or plain[:1]
        for r in plain:
            if r not in keep and any(ex(r)==ex(q) or not ex(r) for q in keep): out.append((r,b))
    return out
if __name__=='__main__':
    o=find({'STAT','SCOL','MSTT','MISC','ALCH','AMMO','CONT','FURN','TREE','IDLM','WEAP','ARMO','BOOK','NOTE'}); print(len(o),collections.Counter(b.ty for r,b in o),collections.Counter(r.f for r,b in o))
    C={c.id:c for c in db.T['CELL']}
    print(collections.Counter((C[r.par].full or C[r.par].ed) if r.par in C else 'outdoors' for r,b in o).most_common(12))
    print(collections.Counter(b.ed for r,b in o).most_common(12))
