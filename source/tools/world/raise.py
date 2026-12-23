from rest import *
Z=pickle.load(open('sunk.pkl','rb')); out=[]
for c,v in Z.items():
    if isinstance(v,str): continue
    for i,a,b,who,fl,fd in v:
        if fl>.05 or REFS[i][6]&0x400: continue
        if who!='land' and not(basemodel(REFS[who][1])[1]=='STAT' and b<60): continue
        r=REFS[i]; w=r[3]; x0,y0=math.floor(r[4][0]/4096),math.floor(r[4][1]/4096)
        if w: ids=[j for x in range(x0-1,x0+2) for y in range(y0-1,y0+2) for j in W[w].get((x,y),())]; lands=[(land.H[(w,x,y)],x,y) for x in range(x0-1,x0+2) for y in range(y0-1,y0+2) if (w,x,y) in land.H]
        else: ids=[j for j,q in REFS.items() if q[2]==r[2] and q[0]=='REFR']; lands=[]
        I=place(ids,lands); own=[k for k,(j,t) in enumerate(I) if j==i]
        h=b+25; q=list(r[4]); q[2]+=h; k=L.add_inst(model(basemodel(r[1])[0]),F(mat(q,r[5])),8); L.commit(); g,wh=below(k,h+20,own,3)
        nm=basemodel(r[1])[2]; on='land' if wh>=0 and I[wh][0] is None else basemodel(REFS[I[wh][0]][1])[2] if wh>=0 else None
        print('%08x %-24s cover %.0f..%.0f by %-24s -> up %.1f on %s'%(i,nm,a,b,'land' if who=='land' else basemodel(REFS[who][1])[2],h-g,on)); out.append((i,b,on,'land' if who=='land' else basemodel(REFS[who][1])[2]))
print(len(out)); json=__import__('json'); json.dump(out,open('raise.json','w'))
