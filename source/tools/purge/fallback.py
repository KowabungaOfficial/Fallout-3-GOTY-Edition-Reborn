# (3) the functions that did not add up: by what is pushed right before each call, and by what the functions at that place of the tables take
import pickle,re,collections,sys
import game as g
OUT,P,slot,IMP,bad=pickle.load(open('out3b.pkl','rb')); R=pickle.load(open('ev.pkl','rb'))
def guess(e,pend):
    m=re.match(r'\[e..(?:\+(0x[0-9a-f]+|\d+))?\]$',e[1]); off=None
    if m: off=int(m.group(1),0) if m.group(1) else 0
    else: off=soff.get(e[2])
    sl=slot.get(off)
    if sl:
        t=sum(sl.values()); c=sorted(sl,key=lambda v:-((v==pend)*4+(v<=pend)*2+sl[v]/t)); return c[0]
    return pend
import capstone
import game as vt
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32)
# the offset in the table for  mov edx,[eax+N] ... call edx : looked up in the bytes before the call
soff={}
def offs(sites):
    for a in R:
        if not R[a]: continue
        for b,(ev,nx,end) in R[a].items():
            if not any(x[0]=='v' and x[2] in sites for x in ev): continue
            reg={}
            for _,sz,m,o in md.disasm_lite(vt.rd(b,end-b+16),b):
                mm=re.match(r'(e..), dword ptr \[e..(?: \+ (0x[0-9a-f]+|\d+))?\]$',o) if m=='mov' else None
                if mm: reg[mm.group(1)]=int(mm.group(2),0) if mm.group(2) else 0
                if m=='call' and re.match(r'e..$',o): soff[_+sz]=reg.get(o)
                if _>=end: break
if __name__=='__main__':
    allv={x[2]:x for a in R if R[a] for ev,_,_ in R[a].values() for x in ev if x[0]=='v'}
    miss={s for s in allv if s not in OUT}; offs(set(allv)); print(len(miss),'missing',sum(1 for s in miss if soff.get(s) is not None),'with offset')
    # how good is this guess where the answer is known?
    good=n=0; new={}
    for a in R:
        if not R[a]: continue
        pops={e[1] for ev,_,_ in R[a].values() for e in ev if e[0]=='pop'}; sv={}
        for ev,_,_ in R[a].values():
            for e in ev:
                if e[0]=='+' and len(e)>2 and e[2] in('ebx','esi','edi','ebp') and e[2] in pops and (e[2] not in sv or e[3]<sv[e[2]]): sv[e[2]]=e[3]
        sv=set(sv.values())
        for ev,_,_ in R[a].values():
            pend=0
            for e in ev:
                if e[0]=='+' and len(e)>2 and e[3] in sv: pend=0
                elif e[0]=='+' and 0<e[1]<=32: pend+=e[1]
                elif e[0]=='v':
                    v=guess(e,pend); s=e[2]
                    if s in OUT:
                        if OUT[s][1]: n+=1; good+=v==OUT[s][0]
                        pend=max(0,pend-OUT[s][0])
                    else: new[s]=v; pend=max(0,pend-v)
                elif e[0]=='call': pend=max(0,pend-(P.get(e[1]) or 0))
                elif e[0]=='imp': pend=max(0,pend-IMP.get(e[1],0))
                else: pend=0
    print('right at %.1f%% of %d known ones; %d new'%(100*good/n,n,len(new)))
    for s,v in new.items(): OUT[s]=(v,False)
    pickle.dump((OUT,P,slot,IMP,bad),open('out4.pkl','wb')); pickle.dump(soff,open('soff.pkl','wb'))
