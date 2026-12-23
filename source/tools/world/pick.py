# pick.py: which hanging things are mistakes, and how far they go down
from rest import *
R=pickle.load(open('rest.pkl','rb')); use=collections.defaultdict(list); H=[]
for c,v in R.items():
    if isinstance(v,str): print('ERR',c); continue
    for b,l in v[1].items(): use[b]+=l
UP={}
for f in('float_in.pkl','float_ex.pkl'):
    for c,v in pickle.load(open(f,'rb')).items():
        for s,gap,who,lo,hi,up in v: UP[tuple(s)]=(up,lo,hi,gap)
st={}
for b,l in use.items():
    a=np.array(l); st[b]=(len(a),float((np.abs(a)<2.5).mean()),float((a<2.5).mean()),float(np.median(a)))
if __name__=='__main__':
    cnt=collections.Counter(); ex=collections.defaultdict(list)
    for c,v in R.items():
        if isinstance(v,str): continue
        for g,(dg,dw),(cg,cw) in v[0]:
            H.append((c,g,dg,dw,cg,cw))
    print(len(H)); 
    L=sorted(st,key=lambda b:-st[b][0]); 
    for lo,hi in((0,.2),(.2,.4),(.4,.6),(.6,.8),(.8,1.01)):
        q=[b for b in L if st[b][0]>=8 and lo<=st[b][2]<hi]; print(lo,hi,len(q),'; '.join('%s %d %.2f/%.2f m%.1f'%(basemodel(b)[2],st[b][0],st[b][1],st[b][2],st[b][3]) for b in q[:45]))
    a=[(h[2],h[4]) for h in H if h[2] is not None and h[4] is not None and h[2]>2.5]; print('drawn gap >2.5:',len(a),'and by collision >2.5',sum(1 for x in a if x[1]>2.5),'<1',sum(1 for x in a if x[1]<1))
