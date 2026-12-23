import sys,collections,struct,pickle; sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/../fixes')
import db,bsa
F=bsa.load(); use=set()
for r in db.T['REFR']:
    n=r.get('NAME')
    if not n: continue
    b=r.ref(n)
    if b in db.G:
        m=db.G[b][-1].str('MODL').lower().lstrip('\\')
        if m and 'meshes\\'+m in F: use.add('meshes\\'+m)
# collision for people's paths and everything that may hold something up is in the same files
by=collections.defaultdict(list)
for m in use: a,sz,o,fl=F[m]; by[a].append((o,sz&0x3fffffff,m))
R=[]
for a,l in by.items():
    l.sort(); cur=None
    for o,s,m in l:
        if cur and o-cur[1]<400000 and o+s-cur[0]<180e6: cur[1]=max(cur[1],o+s)
        else: cur=[o,o+s]; R.append((a,cur))
    print(a,len(l),'ranges',sum(1 for x,c in R if x==a),'MB',round(sum(c[1]-c[0] for x,c in R if x==a)/1e6))
pickle.dump((use,[(a,c[0],c[1]-c[0]) for a,c in R]),open('want.pkl','wb'))
print(len(use),len(R))
