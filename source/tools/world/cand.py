# cand.py: which of the hanging groups are mistakes: tables by kind
from scene import *
RAG={db.G[r.id][-1].ref(r.get('NAME')) for r in db.T['REFR'] if r.get('XRGD')}
CLUT={'MISC','ALCH','AMMO','WEAP','ARMO','BOOK','KEYM','NOTE','CONT','FURN','MSTT'}
def load(fs):
    S=[]
    for f in fs:
        for c,v in pickle.load(open(f,'rb')).items():
            if isinstance(v,str): print('ERR',c,v); continue
            for s,gap,who,lo,hi,up in v: S.append((c,s,gap,who,lo,hi,up))
    return S
if __name__=='__main__':
    S=load(sys.argv[1:]); g=collections.defaultdict(list)
    for c,s,gap,who,lo,hi,up in S:
        if gap is None or gap<3 or any(REFS[i][1] in RAG for i in s): continue
        t={basemodel(REFS[i][1])[1] for i in s}; 
        for i in s: g[basemodel(REFS[i][1])[1:]].append((round(gap),round(up)))
    for ty in('STAT','ACTI','FURN','CONT','TERM','TACT','DOOR','LIGH','MSTT'):
        L=sorted(((k[1],v) for k,v in g.items() if k[0]==ty),key=lambda x:-len(x[1])); print('==',ty,len(L),sum(len(v) for k,v in L))
        print('; '.join('%s %d (%s)'%(k,len(v),','.join('%d/%d'%x for x in v[:3])) for k,v in L[:110]))
