# decodes every function of the game into events that matter to the stack pointer; saved in ev.pkl for solve.py (1)
import sys,struct,pickle,capstone,time
import game as g, game as vt
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32)
T0,T1=0x401000,0xd9a000
code=vt.rd(T0,T1-T0); print(len(code))
starts=sorted(a for a in g.t if T0<=a<T1); S=set(starts)
def ins(a):
    for i in md.disasm_lite(code[a-T0:a-T0+16],a): return i
    return None
def num(s):
    try: return int(s,0)
    except: return None
def func(a):
    todo=[a]; B={}; seen=set()
    while todo:
        b=todo.pop()
        if b in B: continue
        ev=[]; x=b; nxt=[]; eax=None
        while True:
            if x!=b and x in B: nxt=[x]; break
            i=ins(x)
            if not i: ev.append(('bad',)); break
            _,sz,m,o=i; n=x+sz
            if m=='push': ev.append(('+',4,o,x))
            elif m=='pop': ev.append(('pop',o))
            elif m in('pushal',): ev.append(('+',32))
            elif m in('popal',): ev.append(('+',-32))
            elif m=='pushfd': ev.append(('+',4))
            elif m=='popfd': ev.append(('+',-4))
            elif m=='sub' and o.startswith('esp,'):
                v=num(o[5:]); ev.append(('+',v) if v is not None else ('bad',))
            elif m=='add' and o.startswith('esp,'):
                v=num(o[5:]); ev.append(('+',-(v if v<2**31 else v-2**32)) if v is not None else ('bad',))
            elif m=='lea' and o.startswith('esp,'):
                r=o[5:].strip('[] ').replace(' ','')
                if r=='esp': pass
                elif r.startswith('esp+') and num(r[4:]) is not None: ev.append(('+',-num(r[4:])))
                elif r.startswith('esp-') and num(r[4:]) is not None: ev.append(('+',num(r[4:])))
                elif r.startswith('ebp-') and num(r[4:]) is not None: ev.append(('ebp',num(r[4:])))
                elif r.startswith('ebp+') and num(r[4:]) is not None: ev.append(('ebp',-num(r[4:])))
                else: ev.append(('bad',))
            elif m=='mov' and o.replace(' ','')=='ebp,esp': ev.append(('=ebp',0))
            elif m=='lea' and o.replace(' ','').startswith('ebp,[esp') :
                r=o.replace(' ','')[5:].strip('[]'); v=num(r[4:]) if r[3:4]=='+' else -num(r[4:]) if r[3:4]=='-' else 0 if r=='esp' else None
                ev.append(('=ebp',-v) if v is not None else ('noebp',))
            elif m=='mov' and o.replace(' ','')=='esp,ebp': ev.append(('ebp',0))
            elif m=='mov' and o.replace(' ','')=='ebx,esp': ev.append(('=ebx',0))
            elif m=='mov' and o.replace(' ','')=='esp,ebx': ev.append(('ebx',0))
            elif m=='and' and o.startswith('esp,'): ev.append(('and',))
            elif m=='leave': ev.append(('ebp',0)); ev.append(('+',-4))
            elif m=='mov' and o.startswith('esp,'): ev.append(('bad',))
            elif m=='mov' and o.startswith('eax,') and num(o[4:]) is not None: eax=num(o[4:])
            elif m=='call':
                if o.startswith('0x'):
                    t=int(o,16); ev.append(('call',t,eax,n)); 
                    if t in S and noret(t): break
                else:
                    r=o.replace('dword ptr ','').replace(' ','')
                    if r.startswith('[0x'): ev.append(('imp',int(r[1:-1],16),n))
                    else: ev.append(('v',r,n,x))
            elif m.startswith('ret'): ev.append(('ret',num(o) if o else 0)); break
            elif m=='jmp':
                if o.startswith('0x'):
                    t=int(o,16)
                    if t in S and t!=a: ev.append(('tail',t)); break
                    nxt=[t]; break
                r=o.replace('dword ptr ','').replace(' ','')
                if '*4+0x' in r:   # a table
                    tb=int(r[r.index('0x'):-1],16); k=0
                    while k<1024:
                        t=vt.u32(tb+4*k)
                        if not (T0<=t<T1) or abs(t-a)>0x20000: break
                        nxt.append(t); k+=1
                        if tb+4*k in seen: break
                    if not nxt: ev.append(('bad',))
                    break
                ev.append(('vtail',r)); break
            elif m[0]=='j' or m.startswith('loop'):
                t=num(o)
                if t is not None: nxt=[t,n] if not(t in S and t!=a) else [n]
                if t in S and t!=a: ev.append(('ctail',t))
                break
            elif m in('int3',): ev.append(('stop',)); break
            x=n
        B[b]=(ev,nxt,x); todo+=nxt
    return B
NR={}
def noret(t): return t in (0xc06a2b,)
t0=time.time(); R={}
for k,a in enumerate(starts):
    try: R[a]=func(a)
    except Exception as e: R[a]=None
    if k%6000==0: print(k,time.time()-t0,flush=True)
pickle.dump(R,open('ev.pkl','wb')); print(sum(1 for a in R if R[a] is None),'failed')
print(sum(1 for a in R if R[a] for b in R[a].values() for e in b[0] if e[0]=='v'),'virtual calls')
