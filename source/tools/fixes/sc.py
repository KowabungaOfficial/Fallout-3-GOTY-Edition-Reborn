# sc.py: compiles the game's script language the way the game's own editor did
import db,struct,re,pickle
import json,os
_n=json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'names.json')))      # the game's commands, events and lists of names, read from Fallout3.exe
CMD={k:tuple(v[:4])+([tuple(p) for p in v[4]],)+tuple(v[5:]) for k,v in _n['commands'].items()}; EV={k:(tuple(v) if isinstance(v,list) else v) for k,v in _n['events'].items()}
class Err(Exception): pass
AV=['Aggression','Confidence','Energy','Responsibility','Mood','Strength','Perception','Endurance','Charisma','Intelligence','Agility','Luck','ActionPoints','CarryWeight','CritChance','HealRate','Health','MeleeDamage','DamageResist','PoisonResist','RadResist','SpeedMult','Fatigue','Karma','XP','PerceptionCondition','EnduranceCondition','LeftAttackCondition','RightAttackCondition','LeftMobilityCondition','RightMobilityCondition','BrainCondition','Barter','BigGuns','EnergyWeapons','Explosives','Lockpick','Medicine','MeleeWeapons','Repair','Science','SmallGuns','Sneak','Speech','Throwing','Unarmed','InventoryWeight','Paralysis','Invisibility','Chameleon','NightEye','DetectLifeRange','FireResist','WaterBreathing','RadiationRads','BloodyMess','UnarmedDamage','Assistance','ElectricResist','FrostResist','EnergyResist','EmpResist','Variable01','Variable02','Variable03','Variable04','Variable05','Variable06','Variable07','Variable08','Variable09','Variable10','IgnoreCrippledLimbs']
AVI={n.lower():i for i,n in enumerate(AV)}
OPS={'||':2,'&&':1,'==':3,'!=':3,'>':4,'<':4,'>=':4,'<=':4,'+':5,'-':5,'*':6,'/':6,'%':6}
TOK=re.compile(r'\s*(?:("[^"]*"?)|(\|\||&&|==|!=|>=|<=|[><+\-*/%()=])|([A-Za-z0-9_\.\']+)|(,)|(.))')
def toks(l):
    out=[]; p=0
    while p<len(l):
        m=TOK.match(l,p)
        if not m or m.end()==p: break
        p=m.end()
        if m.group(4): continue
        if m.group(1): out.append(m.group(1))
        elif m.group(5):
            if m.group(5).strip(): raise Err('odd character %r'%m.group(5))
        else: out.append(m.group(2) or m.group(3))
    return out
def isnum(t): return re.match(r'^(\d+\.?\d*|\.\d+)$',t) is not None
_vars={}
def vars_of(scr):
    if scr.id not in _vars:
        d={}; idx=None
        for t,v in scr.S:
            if t=='SLSD': idx,fl=struct.unpack_from('<I',v)[0],v[16]
            elif t=='SCVR' and idx is not None: d[v.split(b'\0')[0].decode('latin1').lower()]=(idx,fl&1)
        _vars[scr.id]=d
    return _vars[scr.id]
def script_of(r):
    if r is None: return None
    if r.ty in('REFR','ACHR','ACRE'):
        n=r.get('NAME'); return script_of(db.W(r.ref(n))) if n else None
    s=r.get('SCRI'); return db.W(r.ref(s)) if s else None
def nocom(l):
    q=False
    for i,ch in enumerate(l):
        if ch=='"': q=not q
        elif ch==';' and not q: return l[:i]
    return l
class Comp:
    def __init__(s,lookup=None):
        s.warn=[]; s.refs=[]; s.old={}; s.v={}; s.vl=[]; s.look=lookup or db.E
    def refidx(s,key):
        if key not in s.refs: s.refs.append(key)
        return s.refs.index(key)+1
    def form(s,name):
        n=name.lower()
        if n in('player','playerref'): return 0x14
        r=s.look(n)
        return r.id if r else None
    def var(s,name,write=False):      # a variable of this script, or of another; None if it is neither
        n=name.lower()
        if n in s.v: i,f=s.v[n]; return bytes([0x73 if f else 0x66])+struct.pack('<H',i)
        if '.' in n and not isnum(n):
            a,b=n.split('.',1)
            if a in s.v: return None
            f=s.form(a)
            if f is None: raise Err('unknown name '+a)
            sc=script_of(db.W(f)) if f!=0x14 else None
            if sc is not None and b in vars_of(sc):
                i,fl=vars_of(sc)[b]
                return b'\x72'+struct.pack('<H',s.refidx(('f',f)))+bytes([0x73 if fl else 0x66])+struct.pack('<H',i)
        else:
            r=s.look(n)
            if r is not None and r.ty=='GLOB': return b'\x47'+struct.pack('<H',s.refidx(('f',r.id)))
        return None
    def refparam(s,name):
        n=name.lower()
        if n in s.v and not s.v[n][1]: return b'\x72'+struct.pack('<H',s.refidx(('v',s.v[n][0])))
        f=s.form(n)
        if f is None: raise Err('unknown name '+name)
        return b'\x72'+struct.pack('<H',s.refidx(('f',f)))
    def params(s,ps,t,p,expr):       # the arguments of a function from token p on
        out=b''; n=0
        for ti,(tn,ty,opt) in enumerate(ps):
            if p>=len(t) or (expr and (t[p] in OPS and not(t[p]=='-' and p+1<len(t) and isnum(t[p+1]) and ty in(1,2) and not(opt))) ) or t[p]==')':
                if opt: break
                raise Err('argument %s missing'%tn)
            neg=False; a=t[p]
            if a=='-' : neg=True; p+=1; a=t[p]
            if expr and opt and a.lower() in s.v and ti>0 and False: break
            if ty==0: a=a.strip('"'); out+=struct.pack('<H',len(a))+a.encode('cp1252')
            elif ty in(1,2,23) and isnum(a) or (ty in(1,2) and neg):
                x=float(a); x=-x if neg else x
                if ty==1: out+=b'\x6e'+struct.pack('<i',int(x))
                elif ty==2: out+=b'\x7a'+struct.pack('<d',x)
                else: out+=b'\x6e'+struct.pack('<i',int(x))
            elif ty in(1,2,23):
                v=s.var(a)
                if v is None: raise Err('argument %s: %s'%(tn,a))
                out+=v
            elif ty==5:
                if a.lower() in AVI: out+=struct.pack('<H',AVI[a.lower()])
                else: raise Err('actor value '+a)
            elif ty==8: out+=a.upper()[:1].encode()
            elif ty==18: out+=struct.pack('<H',{'male':0,'female':1}[a.lower()])
            elif ty in(10,28,32,41,51,52,55): out+=s.enum(ty,a)
            elif ty==22: raise Err('variable name argument')
            else: out+=s.refparam(a)
            n+=1; p+=1
        return n,out,p
    def enum(s,ty,a):
        e=ENUM.get(ty,{}).get(a.strip('"').lower())
        if e is None:
            if isnum(a): return struct.pack('<H',int(float(a)))
            raise Err('value %s of kind %d'%(a,ty))
        return struct.pack('<H',e)
    def call(s,name,t,p,expr):
        c=CMD.get(name.lower())
        if not c: raise Err('unknown command '+name)
        op=c[2]; ps=c[4]
        if not ps: return struct.pack('<HH',op,0),p
        n,b,p=s.params(ps,t,p,expr)
        if op in(0x1059,0x11b9,0x100a):      # texts with values in them: the values follow, then how long it shows
            a=t[p:] if not expr else []; q=b''; k=0
            if a and op==0x1059 and len(a)>0 and isnum(a[-1]): dur=float(a.pop())
            else: dur=0.0
            for x in a:
                v=s.var(x)
                if v is None: raise Err('text value '+x)
                q+=v; k+=1
            p=len(t) if not expr else p
            b+=struct.pack('<H',k)+q+(struct.pack('<f',dur) if op==0x1059 else b'')
        return struct.pack('<HHH',op,len(b)+2,n)+b,p
    def expr(s,t):
        out=[]; st=[]; p=0; want=True
        def pop(): out.append(b'\x20'+st.pop().encode())
        while p<len(t):
            x=t[p]
            if x=='(': st.append('('); p+=1; want=True; continue
            if x==')':
                while st and st[-1]!='(': pop()
                if not st: raise Err('bracket')
                st.pop(); p+=1; want=False; continue
            if x in OPS and not(want and x=='-'):
                while st and st[-1]!='(' and (OPS.get(st[-1],9)>=OPS[x]): pop()
                st.append(x); p+=1; want=True; continue
            if x=='-' and want: st.append('~'); p+=1; continue
            if x=='=' : raise Err('single =')
            if not want: raise Err('two values in a row: '+x)
            want=False
            if x[0]=='"': raise Err('string')
            if isnum(x): out.append(b'\x20'+x.encode()); p+=1; continue
            v=s.var(x) if x.lower() not in CMD or x.lower() in s.v else None
            if v is not None: out.append(b'\x20'+v); p+=1; continue
            if '.' in x:
                a,b=x.split('.',1); r=s.refparam(a); c,p=s.call(b,t,p+1,True); out.append(b'\x20'+r+b'\x58'+c); continue
            if x.lower() in CMD: c,p=s.call(x,t,p+1,True); out.append(b'\x20\x58'+c); continue
            f=s.refparam(x); out.append(b'\x20\x5a'+f[1:]); p+=1
        while st:
            if st[-1]=='(': raise Err('bracket open')
            pop()
        return b''.join(out)
    def stmt(s,l):
        t=toks(l); w=t[0].lower()
        if w=='set':
            if len(t)<4 or t[2].lower()!='to': raise Err('set')
            v=s.var(t[1])
            if v is None: raise Err('unknown variable '+t[1])
            e=s.expr(t[3:]); b=v+struct.pack('<H',len(e))+e
            return struct.pack('<HH',0x15,len(b))+b
        if w=='return': return struct.pack('<HH',0x1e,0)
        if '.' in t[0]:
            a,b=t[0].split('.',1); r=s.refparam(a); c,p=s.call(b,t,1,False)
            return struct.pack('<H',0x1c)+r[1:]+c
        c,p=s.call(t[0],t,1,False); return c
    def compile(s,src,full=True):
        L=[]; out=[]
        for ln in re.split(r'\r\n|\n|\r',src):
            ln=nocom(ln); ln=re.sub(r'(?<=[A-Za-z_])\s+\.(?=[A-Za-z])','.',ln); ln=re.sub(r'(?<=[A-Za-z_\d])\.\s+(?=[A-Za-z])','.',ln)
            if re.match(r'^\s*[^\w\s\.(]',ln): s.warn.append('junk line: '+ln.strip()[:40]); continue
            if ln.strip(): L.append(ln.strip())
        i=0; blk=None; ifs=[]; res=b''
        body=[]        # list of [kind,bytes]
        def close_block(b):
            data=b''.join(x[1] for x in b); return data
        for ln in L:
            try:
                w=re.split(r'[\s(,]+',ln)[0].lower()
                if w in('scn','scriptname'): res+=struct.pack('<HH',0x1d,0); continue
                if w in('short','int','long','float','ref','reference') :
                    n=re.split(r'[\s,]+',ln)[1].lower(); i+=1
                    if n in s.v: s.warn.append('declared twice: '+n); continue
                    s.vl.append((re.split(r'[\s,]+',ln)[1],w)); s.v[n]=(s.old[n][0] if n in s.old else max([len(s.vl)]+[x[0]+1 for x in s.old.values()]+[x[0]+1 for x in s.v.values()]) if s.old else len(s.vl),w in('short','int','long')); continue
                if w=='begin':
                    t=toks(ln)[1:]; e=EV.get({'onpackageend':'onpackagedone'}.get(t[0].lower(),t[0].lower()))
                    if not e: raise Err('event '+t[0])
                    op,_,ps=e[0],e[1],e[2]; pb=b''
                    if ps: n,b,p=s.params(ps,t,1,False); pb=struct.pack('<H',n)+b
                    blk=(op,pb); body=[]; ifs=[]; continue
                if w=='end':
                    data=b''.join(x for x in body)+struct.pack('<HH',0x11,0)
                    res+=struct.pack('<HHHI',0x10,6+len(blk[1]),blk[0],len(data))+blk[1]+data; blk=None; body=[]
                    if ifs: raise Err('endif missing')
                    continue
                if w in('if','elseif','else','endif'):
                    if w!='if':
                        if not ifs:
                            s.warn.append('%s without if'%w)
                            if w=='endif': body.append(struct.pack('<HH',0x19,0)); continue
                            if w=='elseif': x=s.expr(toks(ln[len(w):])); body.append(struct.pack('<HHHH',0x18,4+len(x),0,len(x))+x); ifs.append(len(body)-1); continue
                            body.append(struct.pack('<HHH',0x17,2,0)); ifs.append(len(body)-1); continue
                        k=ifs[-1]; hd=body[k]; body[k]=hd[:4]+struct.pack('<H',len(body)-k-1)+hd[6:]
                    if w in('if','elseif'):
                        x=s.expr(toks(ln[len(w):]))
                        body.append(struct.pack('<HHHH',0x16 if w=='if' else 0x18,4+len(x),0,len(x))+x)
                        if w=='if': ifs.append(len(body)-1)
                        else: ifs[-1]=len(body)-1
                    elif w=='else': body.append(struct.pack('<HHH',0x17,2,0)); ifs[-1]=len(body)-1
                    else: body.append(struct.pack('<HH',0x19,0)); ifs.pop()
                    continue
                body.append(s.stmt(ln))
            except Err as e: raise Err('%s  [%s]'%(e,ln[:90]))
        if not full or blk is None and body: res+=b''.join(body)
        return res
ENUM={int(k):v for k,v in _n['enums'].items()}
def seed(c,r):
    for t,v in r.S:
        if t=='SCRO': i=struct.unpack('<I',v)[0]; c.refs.append(('f',0x14 if i&0xffffff==0x14 else db.mapid(r.f,i)))
        elif t=='SCRV': c.refs.append(('v',struct.unpack('<I',v)[0]))
    c.old={k:v for k,v in vars_of(r).items()}
def check(r,src,code,scro,full=True,vars=None):
    c=Comp()
    b=c.compile(src,full); return c,b
if __name__=='__main__':
    import sys,collections
    ok=bad=0; er=collections.Counter(); ex={}
    for r in db.T['SCPT']:
        src=r.get('SCTX'); code=r.get('SCDA')
        if not src or not code: continue
        c=Comp(); seed(c,r)
        try: b=c.compile(src.split(b'\0')[0].decode('cp1252','replace'))
        except Err as e: k=str(e).split('[')[0].split(':')[0]; er[re.sub(r'\b(command|name|value|variable) \S+',r'\1',k)]+=1; ex.setdefault(re.sub(r'\b(command|name|value|variable) \S+',r'\1',k),[]).append((r.ed,str(e))); bad+=1; continue
        except Exception as e: er[repr(e)[:60]]+=1; ex.setdefault(repr(e)[:60],[]).append((r.ed,'')); bad+=1; continue
        if b==code: ok+=1
        else: er['differs']+=1; ex.setdefault('differs',[]).append((r.ed,len(b),len(code)))
    print(ok,'same'); 
    for k,n in er.most_common(25): print(n,k,ex[k][:4])
