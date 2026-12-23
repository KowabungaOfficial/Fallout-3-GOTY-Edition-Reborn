# refs.py: every placed thing: base, place, turn, size, flags -> refs.pkl
import sys; sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/../fixes')
import db,struct,pickle,collections
def run():
    out={}
    cellw={}
    for c in db.T['CELL']: cellw[c.id]=c.par       # world of an outdoor cell, 0: indoors
    for t in('REFR','ACHR','ACRE'):
        for r in db.T[t]:
            n=r.get('NAME'); d=r.get('DATA')
            if not n or not d or len(d)<24: continue
            s=r.get('XSCL'); e=r.get('XESP'); xt=r.get('XTEL')
            out[r.id]=(t,r.ref(n),r.par,cellw.get(r.par,0),struct.unpack('<6f',d[:24]),struct.unpack('<f',s)[0] if s else 1.0,r.fl,(r.ref(e),e[4]) if e else None,
                (r.ref(xt),struct.unpack_from('<6f',xt,4),struct.unpack_from('<I',xt,28)[0] if len(xt)>=32 else 0) if xt else None,r.f)
    pickle.dump(out,open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/refs.pkl','wb'),protocol=4); return out
if __name__=='__main__':
    o=run(); print(len(o)); print(collections.Counter((v[0],bool(v[6]&0x20),bool(v[6]&0x800),v[3]!=0) for v in o.values()).most_common())
    print(sum(1 for v in o.values() if v[8]),'load doors')
