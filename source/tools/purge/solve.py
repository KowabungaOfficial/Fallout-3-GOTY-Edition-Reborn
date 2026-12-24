# how much each function called through a table takes off the stack: what makes every path of every function add up (2, and 4 again after fallback.py)
import pickle,sys,collections,struct,re,time,os
import game as g, game as vt
sys.setrecursionlimit(100000)
R=pickle.load(open('ev.pkl','rb'))
CHK={0xc02ac0}
# what each function takes off the stack
P={}
def purge(a,d=0):
    if a in P: return P[a]
    if a not in R or not R[a] or d>20: return None
    P[a]=None; s=set()
    for ev,nx,x in R[a].values():
        for e in ev:
            if e[0]=='ret': s.add(e[1])
            elif e[0] in('tail','ctail'):
                v=purge(e[1],d+1)
                if v is not None: s.add(v)
    P[a]=s.pop() if len(s)==1 else None
    return P[a]
for a in R: purge(a)
print('purge known',sum(1 for a in R if P[a] is not None),'of',len(R))
# slots: which purges the functions at this offset of any vtable have
F=set(R); slot=collections.defaultdict(collections.Counter)
import re
e=vt.e
for nm,vs,rva,rs,p in vt.S:
    if nm.startswith(b'.rdata') or nm.startswith(b'.data'):
        n=min(rs,len(e)-p)//4; w=struct.unpack_from('<%dI'%n,e,p); i=0
        while i<n:
            if w[i] in F and i>0 and w[i-1] and vt.rtti(vt.B+rva+4*i):
                j=i
                while j<n and w[j] in F and (j==i or not vt.rtti(vt.B+rva+4*j)):
                    if P[w[j]] is not None: slot[4*(j-i)][P[w[j]]]+=1
                    j+=1
                i=j
            else: i+=1
print('slots',len(slot))
IMP={}
def frame(a): pass
class Bad(Exception): pass
BAN={}; LAST=[None]; GL=[]
def solve(a, prior_ok=True):
    LAST[0]=None; ban=BAN.get(a,set())
    B=R[a]; din={}; asg={}; amb=0
    first=a
    preds=collections.defaultdict(list)
    for b in B:
        for t in B[b][1]: preds[t].append(b)
    pops={e[1] for b in B for e in B[b][0] if e[0]=='pop'}; save={}
    for b in B:
        for e in B[b][0]:
            if e[0]=='+' and len(e)>2 and e[2] in('ebx','esi','edi','ebp') and e[2] in pops and (e[2] not in save or e[3]<save[e[2]]): save[e[2]]=e[3]
    save=set(save.values())
    # events of each block as points: a block has n+1 points, between them either a known delta, an unknown site or a reset
    pts={}; ops={}
    for b in B:
        o=[]; eax=None
        for e in B[b][0]:
            k=e[0]
            if k=='+': o.append(('d',e[1],'s') if len(e)>2 and e[3] in save else ('d',e[1]))
            elif k=='pop': o.append(('d',-4))
            elif k=='=ebp': o.append(('setbp',e[1]))
            elif k=='ebp': o.append(('bp',e[1]))
            elif k=='=ebx': o.append(('setbx',0))
            elif k=='ebx': o.append(('bx',0))
            elif k in('and','noebp'): pass
            elif k in('bad','stop'): o.append(('end',None)); break
            elif k=='call':
                if e[1] in CHK: o.append(('d',e[2]) if e[2] is not None else ('?',None))
                else:
                    v=P.get(e[1]); o.append(('d',-(v or 0)) if v is not None else ('u',e[3],None))
            elif k=='imp': o.append(('d',-IMP[e[1]]) if e[1] in IMP else ('u',e[2],('i',e[1])))
            elif k=='v': o.append(('u',e[2],('v',e[1])))
            elif k=='ret': o.append(('end',0)); break
            elif k in('tail',): o.append(('end',0)); break
            elif k=='vtail': o.append(('end',0)); break
        ops[b]=o; pts[b]=[None]*(len(o)+1)
    bp=[None]; bx=[None]
    pts[first][0]=0
    dirty=set(B); need=[b for b in B if any(x[0] in('bp','bx') for x in ops[b])]
    def setp(b,i,v):
        if v is None: return False
        if v<0: raise Bad()
        if pts[b][i] is None: pts[b][i]=v; dirty.add(b); return True
        if pts[b][i]!=v: raise Bad()
        return False
    where={}
    for b in B:
        for x in ops[b]:
            if x[0]=='u': where.setdefault(x[1],set()).add(b)
    def prop():
        while dirty:
            b=dirty.pop(); p=pts[b]; o=ops[b]
            for rng in (range(len(o)),range(len(o)-1,-1,-1)):
                for i in rng:
                    k=o[i][0]
                    if k=='d' or (k=='u' and o[i][1] in asg):
                        d=o[i][1] if k=='d' else -asg[o[i][1]]
                        if p[i] is not None: setp(b,i+1,p[i]+d)
                        if p[i+1] is not None: setp(b,i,p[i+1]-d)
                    elif k=='u':
                        if p[i] is not None and p[i+1] is not None:
                            v=p[i]-p[i+1]
                            if v<0 or v>400 or v%4: raise Bad()
                            asg[o[i][1]]=v; dirty.update(where[o[i][1]])
                    elif k in('setbp','setbx'):
                        if p[i] is not None:
                            setp(b,i+1,p[i]); q=bp if k=='setbp' else bx
                            if q[0] is None: q[0]=p[i]+o[i][1]; dirty.update(need)
                        if p[i+1] is not None: setp(b,i,p[i+1])
                    elif k=='bp':
                        if bp[0] is not None: setp(b,i+1,bp[0]+o[i][1])
                    elif k=='bx':
                        if bx[0] is not None: setp(b,i+1,bx[0])
                    elif k=='end':
                        if o[i][1]==0: setp(b,i,0)
            if not(o and o[-1][0]=='end'):
                if p[-1] is not None:
                    for t in B[b][1]: setp(t,0,p[-1])
                else:
                    for t in B[b][1]:
                        if pts[t][0] is not None: setp(b,len(o),pts[t][0]); break
            if p[0] is not None:
                for q in preds[b]:
                    if not(ops[q] and ops[q][-1][0]=='end'): setp(q,len(ops[q]),p[0])
    def score(site,v,pend,d):
        s=5. if v==pend else 1. if v<pend else -4.
        if site[2] and site[2][0]=='v':
            m=re.match(r'\[e..(?:\+(0x[0-9a-f]+|\d+))?\]$',site[2][1]); off=None
            if m: off=int(m.group(1),0) if m.group(1) else 0
            else: off=soff.get(site[1])
            sl=slot.get(off) if off is not None else None
            if sl: t=sum(sl.values()); s+= 2+2*sl[v]/t if v in sl else -1.5
        return s
    prop(); guesses=set()
    for guard in range(4000):
        # the shortest open stretch
        best=None
        for b in B:
            p=pts[b]; o=ops[b]; i=0
            while i<len(o):
                if p[i] is not None and o[i][0]=='u' and o[i][1] not in asg:
                    j=i+1; n=1
                    while j<len(o) and p[j] is None:
                        if o[j][0]=='u' and o[j][1] not in asg: n+=1
                        elif o[j][0] in('bp','bx'): break
                        j+=1
                    known=j<=len(o) and p[j] is not None
                    key=(0 if known else 1,n,b)
                    if best is None or key<best[0]: best=(key,b,i,j if known else None)
                    i=j if j>i else i+1
                else: i+=1
        if not best: break
        _,b,i,j=best; p=pts[b]; o=ops[b]
        # pushes waiting at i
        pend=0; q=i-1
        while q>=0 and o[q][0]=='d' and len(o[q])<3 and 0<o[q][1]<=32: pend+=o[q][1]; q-=1
        memo={}
        def go(x,d,pend,depth):
            key=(x,d,pend)
            if key in memo: return memo[key]
            r=memo[key]=go_(x,d,pend,depth); return r
        def go_(x,d,pend,depth):
            # returns (score,[(site,v)...]) for o[x:j]
            while x<(j if j is not None else i+1) and not(o[x][0]=='u' and o[x][1] not in asg):
                k=o[x]
                dd=k[1] if k[0]=='d' else -asg[k[1]] if k[0]=='u' else 0
                d+=dd; pend=pend+dd if dd<0 or dd<=32 else 0; pend=0 if len(k)>2 and k[0]=='d' else max(0,pend); x+=1
            if j is not None and x>=j: return (0.,[]) if d==p[j] else None
            if j is None and x>=i+1: return (0.,[])
            bst=None; left=sum(1 for y in range(x,j) if o[y][0]=='u' and o[y][1] not in asg) if j is not None else 1
            c=sorted([v for v in range(0,min(d,160)+1,4) if (o[x][1],v) not in ban],key=lambda v:-score(o[x],v,pend,d))[:8 if left<=12 else 5]
            if left==1 and j is not None: c=[v for v in range(0,min(d,400)+1,4) if (o[x][1],v) not in ban]
            for v in c:
                r=go(x+1,d-v,max(0,pend-v),depth+1)
                if r is None: continue
                s=score(o[x],v,pend,d)+r[0]
                if bst is None or s>bst[0]: bst=(s,[(o[x][1],v)]+r[1])
            return bst
        r=go(i,p[i],pend,0)
        if r is None: raise Bad()
        site,v=r[1][0]; LAST[0]=(site,v); GL.append(LAST[0])
        if j is not None:
            for site,v in r[1]: asg[site]=v; guesses.add(site); dirty.update(where[site])
        else: asg[site]=v; guesses.add(site); dirty.update(where[site])
        prop()
    return asg,guesses
import os
soff=pickle.load(open('soff.pkl','rb')) if os.path.exists('soff.pkl') else {}
if __name__=='__main__':
    t0=time.time()
    for rnd in range(3):
        stat=collections.Counter(); OUT={}; votes=collections.defaultdict(collections.Counter); sure=0; bad=[]
        for a in R:
            if not any(x[0] in('v','imp') for ev,_,_ in R[a].values() for x in ev): continue
            ok=False
            for t in range(150 if rnd==2 else 1):
                GL.clear()
                try: s,gs=solve(a); ok=True; break
                except (Bad,RecursionError):
                    if not GL: break
                    # the last choice was wrong, or an earlier one: ban them in turn
                    k=GL[-1-(t%3 if t%3<len(GL) else 0)]; BAN.setdefault(a,set()).add(k)
            if not ok: stat['bad']+=1; bad.append(a); BAN.pop(a,None); continue
            BAN.pop(a,None)
            stat['ok']+=1
            for ev,_,_ in R[a].values():
                for x in ev:
                    if x[0]=='imp' and x[2] in s: votes[x[1]][s[x[2]]]+=1 if x[2] in gs else 5
                    if x[0]=='v' and x[2] in s: OUT[x[2]]=(s[x[2]],x[2] not in gs)
        n=0
        for i,c in votes.items():
            v,k=c.most_common(1)[0]
            if k>=.6*sum(c.values()): IMP[i]=v
        print(rnd,dict(stat),len(OUT),'solved',sum(1 for v in OUT.values() if v[1]),'without a guess',len(IMP),'imports',round(time.time()-t0),flush=True)
    pickle.dump((OUT,P,dict(slot),IMP,bad),open('out3b.pkl','wb'))
