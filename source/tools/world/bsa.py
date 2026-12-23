# bsa.py: names (and places) of all files in the game's archives, from the pieces fetched from the PC
import struct,os,pickle
N=['Fallout - Textures','Fallout - Meshes','Fallout - Sound','Fallout - Voices','Fallout - MenuVoices']+[d+x for d in('Anchorage','ThePitt','BrokenSteel','PointLookout','Zeta') for x in(' - Main',' - Sounds')]+['Fallout - Misc']
D=__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/dir%02d.bin'
def load():
    if os.path.exists(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/bsa.pkl'): return pickle.load(open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/bsa.pkl','rb'))
    out={}
    for i,n in enumerate(N):
        p=D%i if i<15 else __import__('os').environ.get('FALLOUT3','.')+'/Data/Fallout - Misc.bsa'
        b=open(p,'rb').read(); ver,off,fl,nf,nn,lf,ln,ff=struct.unpack_from('<IIIIIIII',b,4)
        need=off+nf*16+nf+lf+nn*16+ln; assert need<=len(b),(n,need)
        cnt=[struct.unpack_from('<QII',b,off+16*k)[1] for k in range(nf)]; p=off+16*nf; L=[]
        for c in cnt:
            l=b[p]; fo=b[p+1:p+l].decode('cp1252').lower(); p+=1+l
            for k in range(c): h,sz,o=struct.unpack_from('<QII',b,p); L.append((fo,sz,o)); p+=16
        nm=b[p:p+ln].split(b'\0')
        for (fo,sz,o),f in zip(L,nm): out[fo+'\\'+f.decode('cp1252').lower()]=(n,sz,o,fl)
    pickle.dump(out,open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/bsa.pkl','wb')); return out
if __name__=='__main__':
    F=load(); import collections; print(len(F),collections.Counter(v[0] for v in F.values())); print(collections.Counter(k.split('\\')[0] for k in F).most_common(8))
