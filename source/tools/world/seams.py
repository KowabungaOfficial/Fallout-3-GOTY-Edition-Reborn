# seams.py: cracks between neighboring squares of land -> fixes/world_land.json
import sys; sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/../fixes'); sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from land import *
import math
import json
def normals(r):
    v=r.get('VNML'); return np.frombuffer(v,'<i1').reshape(33,33,3) if v else None
if __name__=='__main__':
    # how the editor made the normals: check a formula against what is there
    err=[]
    for k in list(H)[1000:1100]:
        h=H[k]; n=normals(LAND[k]); gx=(h[1:-1,2:]-h[1:-1,:-2])/256; gy=(h[2:,1:-1]-h[:-2,1:-1])/256
        m=np.stack([-gx,-gy,np.ones_like(gx)],2); m/=np.linalg.norm(m,axis=2,keepdims=True); err.append(np.abs(m*127-n[1:-1,1:-1]).max(2).ravel())
    e=np.concatenate(err); print('normals: off by',np.percentile(e,[50,90,99]))
    LIM={0x3c:36}
    SKIPW={0xa74,0x4d49b,0x2f222}      # Megaton, Oasis, Paradise Falls: behind walls and cliffs, never seen
    H0={k:v.copy() for k,v in H.items()}; stiff=set()
    while True:
     fixes={}; rep=[]; H.clear(); H.update({k:v.copy() for k,v in H0.items()})
     for w in {k[0] for k in H}-SKIPW:
         g=collections.defaultdict(list)
         for k in H:
             if k[0]!=w or max(abs(k[1]),abs(k[2]))>LIM.get(w,60): continue
             h=H[k]
             for i in range(33):
                 for r,c in {(0,i),(32,i),(i,0),(i,32)}: g[(k[1]*32+c,k[2]*32+r)].append((k,r,c,h[r,c]))
         for p,l in g.items():
             hs=[x[3] for x in l]; d=max(hs)-min(hs)
             if d<=.5 or len(l)<2: continue
             if d>1100: rep.append((w,p,d)); continue
             cnt=collections.Counter(hs).most_common(); 
             t=cnt[0][0] if len(l)>2 and cnt[0][1]>len(l)/2 else (max(hs)+min(hs))/2
             st=[x[3] for x in l if x[0] in stiff]
             if st: t=st[0]
             for k,r,c,v in l:
                 if k in stiff: continue
                 b=struct.unpack_from('<f',LAND[k].get('VHGT'))[0]*8; q=math.floor((t-b)/8+.5)*8+b
                 if abs(q-v)>.5: fixes.setdefault(k,{})[(r,c)]=q
             # both on the same lattice?
     print('left alone, too high a step:',collections.Counter(db.G[x[0]][-1].ed for x in rep))
     out={}; bad=0; new=set()
     for k,ch in fixes.items():
         h=H[k].copy(); 
         for (r,c),q in ch.items():
             dl=q-h[r,c]
             # the row behind follows half way where the step is high
             if abs(dl)>40:
                 r2=min(max(r,1),31) if r in(0,32) else r; c2=min(max(c,1),31) if c in(0,32) else c
                 if (r2,c2) not in ch: h[r2,c2]+=round(dl/2/8)*8
             h[r,c]=q
         off=struct.unpack_from('<f',LAND[k].get('VHGT'))[0]*8; u=np.round((h-off)/8).astype(int); d=np.zeros((33,33),int); d[0,0]=u[0,0]; d[1:,0]=u[1:,0]-u[:-1,0]; d[:,1:]=u[:,1:]-u[:,:-1]
         if np.abs(d).max()>127: bad+=1; new.add(k); continue
         H[k]=h; out[k]=(d,h)
     if not new-stiff: break
     stiff|=new; print('left as they are, the neighbor moves:',stiff)
    # do they close now
    left=0
    for k in out:
        for dx,dy in((1,0),(0,1),(-1,0),(0,-1)):
            q=(k[0],k[1]+dx,k[2]+dy)
            if q in H:
                a={(1,0):H[k][:,32],(0,1):H[k][32,:],(-1,0):H[k][:,0],(0,-1):H[k][0,:]}[(dx,dy)]; b={(1,0):H[q][:,0],(0,1):H[q][0,:],(-1,0):H[q][:,32],(0,-1):H[q][32,:]}[(dx,dy)]
                if np.abs(a-b).max()>.5: left+=1; print('still open',k,(dx,dy),np.abs(a-b).max())
    print(len(out),'squares changed',bad,'not possible',left,'still open'); print(collections.Counter(db.G[k[0]][-1].ed for k in out))
    J=[]
    for k,(d,h) in out.items():
        r=LAND[k]; was=heights(r); ch=[(int(a),int(b)) for a,b in zip(*np.nonzero(np.abs(h-was)>.5))]
        n=normals(r).copy() if normals(r) is not None else None
        if n is not None:
            for a,b in ch:
                def at(y,x):
                    cx,cy=k[1],k[2]
                    if x<0: cx-=1;x+=32
                    if x>32: cx+=1;x-=32
                    if y<0: cy-=1;y+=32
                    if y>32: cy+=1;y-=32
                    g=H.get((k[0],cx,cy)); return None if g is None else g[y,x]
                x0,x1,y0,y1=at(a,b-1),at(a,b+1),at(a-1,b),at(a+1,b); hh=h[a,b]
                gx=((x1 if x1 is not None else hh)-(x0 if x0 is not None else hh))/(128*((x1 is not None)+(x0 is not None)) or 1); gy=((y1 if y1 is not None else hh)-(y0 if y0 is not None else hh))/(128*((y1 is not None)+(y0 is not None)) or 1)
                m=np.array([-gx,-gy,1]); m/=np.linalg.norm(m); n[a,b]=np.round(m*127)
        J.append([r.id,[k[0],k[1],k[2]],[[a,b,round(float(was[a,b])),round(float(h[a,b]))] for a,b in ch],d.astype('i1').tobytes().hex(),n.tobytes().hex() if n is not None else None])
    json.dump(J,open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/world_land.json','w')); print('points moved',sum(len(j[2]) for j in J),'largest',max(abs(c[2]-c[3]) for j in J for c in j[2]))
