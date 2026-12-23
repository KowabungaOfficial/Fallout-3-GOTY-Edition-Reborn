from fixlib import *
# found by comparing the edges of all path meshes (tools/world/navfix.py)
group('Paths')
_p=world('paths.json'); _c=collections.Counter()
fix("People walk across %d places where two pieces of the walking paths touched and did not know each other"%len(_p['inner']))
for i,k,j,q,e in _p['inner']:
    m=Mesh(i)
    if m.open(k,j) and m.open(q,e): m.set(k,j,q,False); m.set(q,e,k,False)
    else: raise Bad('%08x %d %d'%(i,k,q))
def _links():
    n=0
    for a,b,kind in _p['link']:
        x,y=Mesh(a[0]),Mesh(b[0])
        try: rawid(x.r.f,b[0]); rawid(y.r.f,a[0])
        except Bad: _c['not nameable']+=1; continue
        x.link(a[1],a[2],b[0],b[1]); y.link(b[1],b[2],a[0],a[1]); n+=1
    return n
_n=_links(); fix("%d links between the walking paths of neighboring places that were missing, most of them where squares of the Wasteland meet"%_n)
def _repair():
    n=0
    for i,k,j,e,to,*_ in _p['unlink']:
        m=Mesh(i)
        if to=='gone': m.set(k,j,-1,False)
        else:
            try: g=rawid(m.r.f,to[0])
            except Bad: _c['not nameable']+=1; continue
            struct.pack_into('<IH',m.x,10*e+4,g,to[1]); m.to.add(to[0]); o=Mesh(to[0])
            try:
                if o.open(to[1],to[2]): rawid(o.r.f,i); o.link(to[1],to[2],i,k)
            except Bad: _c['not nameable']+=1
        n+=1
    return n
fix("%d links in the walking paths that led to pieces that do not exist, or back to the wrong one"%_repair())
fix("%d doors people could come in by but not go out by: the walking paths on one side ended in front of the door and did not know it"%len(_p['doors']))
for d,i,k in _p['doors']: Mesh(i).door(k,d)
paths_write()
