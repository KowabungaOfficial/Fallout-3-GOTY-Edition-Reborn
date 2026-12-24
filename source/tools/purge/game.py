# The game's program and where its functions start. FO3_EXE is the game's own Fallout3.exe (GOG, 1.7.0.3). starts.bin has the
# functions (distances from one to the next, 7 bits a byte). With F3_DECOMP, a copy of github.com/momusdigital/f3_decomp, its
# build/units.json is taken instead, which names small pieces of functions as well: a few more calls, a few more mistakes.
import os,struct
e=open(os.environ.get('FO3_EXE','Fallout3.exe'),'rb').read(); B=0x400000
pe=struct.unpack_from('<I',e,0x3c)[0]; n=struct.unpack_from('<H',e,pe+6)[0]; o=struct.unpack_from('<H',e,pe+20)[0]
S=[struct.unpack_from('<8sIIII',e,pe+24+o+40*i) for i in range(n)]
def rd(va,l):
    for nm,vs,rva,rs,p in S:
        if B+rva<=va<B+rva+rs: return e[p+va-B-rva:][:l]
    return b''
def u32(va):
    b=rd(va,4); return struct.unpack('<I',b)[0] if len(b)==4 else 0
def rtti(vt):
    c=u32(vt-4); t=u32(c+12) if c else 0; b=rd(t+8,120) if t else b''; return b.split(b'\0')[0].decode('latin1') if b.startswith(b'.?A') else ''
t=set()
if 'F3_DECOMP' in os.environ:
    import json
    t={int(f['address'],16) for x in json.load(open(os.path.join(os.environ['F3_DECOMP'],'build','units.json')))['units'] for f in x['functions']}
else:
    a=0x401000; d=k=0
    for b in open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'starts.bin'),'rb').read():
        d|=(b&127)<<k; k+=7
        if b<128: a+=d; t.add(a); d=k=0
