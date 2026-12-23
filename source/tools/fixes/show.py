# show.py <editor id or form id>...: a record in readable form (quest with stages, topic with its answers, script source)
import sys
import db,struct,re
from gcode import *
def nm(i):
    if i==0: return '0'
    w=db.W(i); return (w.ed or '%s:%08x'%(w.ty,w.id)) if w else '!%08x'%i
def out_piece(p,ind='      '):
    lab,src,code,refs,h=p
    for l in re.split(r'\r\n|\n',src or ''):
        l=l.rstrip()
        if l.strip(): print(ind+l.replace('\t','  '))
def info(r):
    d=r.get('DATA',b'\0'*4); fl=struct.unpack_from('<H',d,2)[0] if len(d)>=4 else d[2] if len(d)>2 else 0
    F=[n for b,n in((1,'Goodbye'),(2,'Random'),(4,'SayOnce'),(8,'RunImm'),(16,'InfoRefusal'),(32,'RandomEnd'),(64,'RunForRumors'),(128,'SpeechChallenge'),(256,'SayOnceADay'),(512,'AlwaysDarken')) if fl&b]
    print('  INFO %08x %s q=%s %s'%(r.id,'('+db.FILES[r.f]+')' if r.f else '',nm(r.ref(r.get('QSTI')))if r.get('QSTI') else '',' '.join(F)),'prompt: '+r.str('RNAM') if r.get('RNAM') else '')
    for c in conds(r): print('      ? '+str(c))
    for v in r.all('NAM1'): print('      "%s"'%v.split(b'\0')[0].decode('cp1252','replace'))
    if r.get('ANAM'): print('      speaker',nm(r.ref(r.get('ANAM'))))
    for t in('TCLT','TCLF','NAME','TCFU'):
        for v in r.all(t): print('      %s %s'%({'TCLT':'choice','TCLF':'link from','NAME':'add topic','TCFU':'follow-up'}[t],nm(r.ref(v))))
    ps=pieces(r)
    for i,p in enumerate(ps):
        if p[1] and p[1].strip(): print('      [%s]'%('begin' if i==0 else 'end')); out_piece(p,'        ')
KIDS=None
def kids(i):
    global KIDS
    if KIDS is None:
        KIDS={}
        for r in db.T['INFO']: KIDS.setdefault(r.par,[]).append(r)
    return KIDS.get(i,[])
def show(r):
    print('=== %s %08x %s "%s" %s flags %x'%(r.ty,r.id,r.ed,r.full,[db.FILES[x.f] for x in db.G[r.id]],r.fl))
    if r.ty=='INFO': print(' topic',nm(r.par),'"%s"'%db.W(r.par).full); info(r); return
    if r.ty=='DIAL':
        for i in kids(r.id): info(i)
        return
    if r.ty=='QUST':
        d=r.get('DATA',b''); print(' data',d.hex(),'script',nm(r.ref(r.get('SCRI'))) if r.get('SCRI') else '-')
        ps=iter(pieces(r)); st=None; log=''; inobj=False
        for t,v in r.S:
            if t=='INDX': print('  stage',struct.unpack_from('<h',v)[0])
            elif t=='QSDT': print('    entry',{0:'',1:'COMPLETE',2:'FAIL'}.get(v[0],v[0]))
            elif t=='CTDA': print('    ? '+str(Cond(r,v)))
            elif t=='CNAM': print('    log "%s"'%v.split(b'\0')[0].decode('cp1252','replace'))
            elif t=='SCHR': p=next(ps); out_piece(p)
            elif t=='QOBJ': print('  objective',struct.unpack_from('<i',v)[0])
            elif t=='NNAM': print('    "%s"'%v.split(b'\0')[0].decode('cp1252','replace'))
            elif t=='QSTA': print('    target',nm(r.ref(v)),v[4])
        return
    if r.ty=='SCPT': out_piece((None,r.str('SCTX') if False else r.get('SCTX',b'').split(b'\0')[0].decode('cp1252','replace'),None,None,None),'  '); return
    for t,v in r.S:
        if t in('EDID','OBND','SCDA','SCHR','SLSD','SCVR','SCRO','SCRV','MODT','NIFZ','NIFC','NIFT','MOD2T','FGGS','FGGA','FGTS'): continue
        if t=='CTDA': print('  ? '+str(Cond(r,v))); continue
        if t=='SCTX': out_piece((0,v.split(b'\0')[0].decode('cp1252','replace'),0,0,0)); continue
        x=v[:-1]
        if len(v)>1 and v[-1]==0 and all(9<=c<127 or c>=145 for c in x) and len(x)>1: s='"%s"'%x.decode('cp1252','replace')
        elif len(v)==4: 
            i=r.ref(v); s=nm(i) if db.W(i) else '%d / %g'%(struct.unpack('<i',v)[0],struct.unpack('<f',v)[0])
        else: s=v[:64].hex(' ')+(' ...%d'%len(v) if len(v)>64 else '')
        print('  %s %s'%(t,s))
if __name__=='__main__':
    for a in sys.argv[1:]:
        r=db.E(a) or (db.W(int(a,16)) if re.match(r'^(0x)?[0-9a-fA-F]+$',a) else None)
        if r: show(r)
        else: print('nothing called',a)
