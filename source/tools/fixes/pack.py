# pack.py: turns the fixes into fixes.bin (see records.cpp)
import sys,struct,zlib,difflib; sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import fixlib,runfix,db
def ops(old,new):
    out=[]; sm=difflib.SequenceMatcher(None,[(t,bytes(v)) for t,v in old],[(t,bytes(v)) for t,v in new],autojunk=False)
    for tag,a1,a2,b1,b2 in sm.get_opcodes():
        if tag=='equal': continue
        n=min(a2-a1,b2-b1)
        for k in range(n): out.append((0,a1+k,old[a1+k],new[b1+k]))
        for k in range(a1+n,a2): out.append((1,k,old[k],None))
        for k in range(b1+n,b2): out.append((2,a2,None,new[k]))
    out.sort(key=lambda o:(o[1],0 if o[0]==2 else 1)); return out
def apply(old,o):
    r=[]; o=list(o); i=0
    for idx in range(len(old)+1):
        keep=idx<len(old)
        while o and o[0][1]==idx:
            k,_,w,n=o.pop(0)
            if k==2: r.append(tuple(n))
            else:
                keep=False
                if k==0: r.append(tuple(n))
        if keep: r.append(tuple(old[idx]))
    return r
def build(path):
    E=[]; blob=b''
    for (f,i),s in fixlib.NEW.items():
        r=next(x for x in db.G[i] if x.f==f)
        # the script's source text is not needed to run it
        olds=r.S; news=[]; ox=[v for t,v in olds if t=='SCTX']; k=0
        for t,v in s:
            if t=='SCTX' and k<len(ox): v=ox[k]; k+=1
            news.append((t,bytes(v)))
        if any(t=='SCTX' for t,v in s) and len([1 for t,v in s if t=='SCTX'])>len(ox): news=[(t,v) for t,v in news if t!='SCTX' or v in ox]
        o=ops(olds,news); fl=fixlib.FLAGS.get((f,i),r.fl)
        if not o and fl==r.fl: continue
        assert apply(olds,o)==news,r
        own=1 if f==0 or i>>24 else 0
        E.append((f,own,i&0xffffff,r.ty,r.fl,fl,o))
    E.sort(key=lambda e:(e[0]*2+e[1],e[2])); at=28*len(E)-0; head=b''; body=b''
    size=struct.calcsize('<BBHIIIII'); at=size*len(E)
    for f,own,i,ty,f0,f1,o in E:
        head+=struct.pack('<BBHI4sIII',f,own,len(o),i,ty.encode(),f0,f1,at+len(body))
        for k,x,w,n in o:
            t=(n or w)[0]; ob=w[1] if w else b''; nb=n[1] if n else b''
            body+=struct.pack('<BBH4sIII',k,0,x,t.encode(),zlib.crc32(ob),len(ob),len(nb))+nb
    raw=head+body; open(path,'wb').write(b'F3FX'+struct.pack('<II',len(E),len(raw))+zlib.compress(raw,9))
    print(len(E),'records,',sum(len(e[6]) for e in E),'changes,',len(raw),'bytes, packed',len(zlib.compress(raw,9)))
if __name__=='__main__':
    e=runfix.run(); print(e,'wrong'); build(sys.argv[1] if len(sys.argv)>1 else 'fixes.bin')
