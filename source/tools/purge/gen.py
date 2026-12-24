# (5) purge_tab.inc: for each call through a table of functions (by the address after it, ascending) how much the called one takes off the stack
import pickle,sys
OUT=pickle.load(open('out4.pkl','rb'))[0]
if len(sys.argv)>2: OUT={**pickle.load(open(sys.argv[2],'rb'))[0],**OUT}      # gen.py <out> <another run's out4.pkl>: fills in what is missing
b=bytearray(); last=0x401000; n=0
for a in sorted(OUT):
    v,sure=OUT[a]
    if v//4>62: continue
    d=a-last; last=a; n+=1
    while d>=128: b.append(d&127|128); d>>=7
    b.append(d); b.append(v//4 | (0 if sure else 64))
with open(sys.argv[1] if len(sys.argv)>1 else '../../src/purge_tab.inc','w') as f:
    f.write('// made by tools/purge (gen.py): %d calls\n'%n)
    for i in range(0,len(b),64): f.write(','.join(map(str,b[i:i+64]))+',\n')
print(n,len(b))
