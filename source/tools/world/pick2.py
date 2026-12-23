from pick import *
import json
for c,v in R.items():
    if isinstance(v,str): continue
    for g,(dg,dw),(cg,cw) in v[0]: H.append((c,g,dg,dw,cg,cw))
ragpos=collections.defaultdict(list)
for i,v in REFS.items():
    if v[1] in RAG and v[0]=='REFR': ragpos[(v[3] or v[2],int(v[4][0]//200),int(v[4][1]//200))].append(v[4])
# actors sit and lie on things, too
def near_rag(i):
    v=REFS[i]; x,y,z=v[4][:3]; k=v[3] or v[2]
    for a in(-1,0,1):
        for b in(-1,0,1):
            for p in ragpos.get((k,int(x//200)+a,int(y//200)+b),()):
                if math.hypot(p[0]-x,p[1]-y)<65 and -20<z-p[2]<80: return True
    return False
WZ={}
for c in db.T['CELL']:
    w=c.get('XCLW')
    if w: WZ[c.id]=struct.unpack('<f',w)[0]
WD={w.id:(struct.unpack('<2f',w.get('DNAM'))[1] if w.get('DNAM') else -1e9) for w in db.T['WRLD']}
def water(i):
    v=REFS[i]; z=WZ.get(v[2]); 
    if v[3]:
        k=(v[3],math.floor(v[4][0]/4096),math.floor(v[4][1]/4096)); c=land.CELL.get(k); z=WZ.get(c.id) if c else None
        if z is None or abs(z)>1e6: z=WD.get(v[3],-1e9)
    return z if z is not None and abs(z)<1e6 else None
SKIPN=('Boat','Buoy','Water','Cattail','Vertibird','FX','Raider','Poster','Sign','letter','Exit','DollHanging','Hanging','Chain','CollisionM','BlackPlane','Light','Lamp','WashMonElev','Bramble','Vine','Ivy','Moss','Punga','Cable','Wire','Rope','Fence','Rail','Sconce','Stitches','Curtain','Drape','Banner','Flag','Trigger','Marker','Emitter','Radio','Talker','LOD','Shade','Kudzu','Elevator','Crane','DLCAnch','Prime','FirstAidKit','DrugKit','ElectricBox','Automat','TrapGas','Mine','Hatch','Stalactite','ConveyorBeltWall','Awning','Handbrake','Glasses','Hat','trap','Trap','ACTIVATOR')
KEEPN=('ParkingLotLight','StreetLight')
DROP=[]; why=collections.Counter(); byname=collections.defaultdict(list)
def kind(i): return basemodel(REFS[i][1])
for c,g,dg,dw,cg,cw in H:
    if dg is None: why['nothing below']+=1; continue
    if dg<2.6: why['stands']+=1; continue
    up,lo,hi,gap0=UP[tuple(g)]
    inside=REFS[g[0]][3]==0
    if inside and up>3500: why['outside the rooms']+=1; continue
    if any(near_rag(i) for i in g): why['near a skeleton']+=1; continue
    ks=[kind(i) for i in g]; size=max(hi[k]-lo[k] for k in range(3))
    if any(any(s in k[2] for s in SKIPN) and not any(s in k[2] for s in KEEPN) for k in ks): why['kind of thing that hangs']+=1; continue
    lead=min(g,key=lambda i:REFS[i][4][2]); clut=all(k[1] in CLUT for k in ks)
    dyn=all(dynamic(REFS[i][1]) for i in g)
    S1=[st.get(REFS[i][1],(0,0,0,0)) for i in g]
    if not all(s[0]>=6 and s[2]>=(.6 if clut else .85) for s in S1): why['kind that does not always stand']+=1; continue
    if any(k[0].startswith(('meshes\\architecture','meshes\\dungeons')) and k[1]=='STAT' and size>400 for k in ks): why['part of a building']+=1; continue
    if any('RockCanyon' in k[2] or 'rockcanyon' in k[0] for k in ks) and (up<4000 or dg>80): why['cliff']+=1; continue
    wz=water(lead)
    if wz is not None and lo[2]<wz+60 and lo[2]-dg<wz-5: why['on or in the water']+=1; continue
    d=dg
    if dyn:
        if cg is None: why['no collision below']+=1; continue
        if cg<2.6: why['lies on the collision shape']+=1; continue
        d=min(dg,cg)
    if d>(400 if clut else 200): why['too far']+=1; continue
    big_=[k for k in ks if k[1]=='STAT' and any(t in k[2] for t in ('Pipe','Cor','Wall','Corner','Beam','Scf','Bridge','Stair','Duct','Tube','Ceil','Facade','SWSingle','Antenna','HoldingTank','Shelf','Shelves','MetalGroup','ChunkCluster','Girder','Pod','Floor','Panel'))]
    if big_ and d>12: why['part of a structure']+=1; continue
    if any(k[1]=='STAT' and 'Tree' not in k[2] for k in ks) and d>60: why['a static thing, far']+=1; continue
    if any(k[1]=='DOOR' for k in ks): why['door']+=1; continue
    d=d-(.8 if dyn else .3)
    if d<2.2: why['too little']+=1; continue
    DROP.append((c,g,round(d,2),dw,cg,size)); why['down']+=1; byname[ks[0][1:]].append(d)
if __name__=='__main__':
    print(why.most_common()); print(len(DROP),'groups',sum(len(x[1]) for x in DROP),'things')
    for ty in sorted({k[0] for k in byname}): print('==',ty,sum(len(v) for k,v in byname.items() if k[0]==ty),'; '.join('%s %d(%s)'%(k[1],len(v),','.join('%.0f'%x for x in sorted(v)[::max(1,len(v)//4)][:5])) for k,v in sorted(byname.items(),key=lambda x:-len(x[1])) if k[0]==ty)[:5200])
    json.dump([[g,d] for c,g,d,dw,cg,s in DROP],open('drop.json','w'))
    up=[]
    for i,b,on,who in json.load(open('raise.json')):
        if b>60 or any(t in who for t in('ShelvesWooden','FilingCab','Typewriter','Microsc','Microfiche','FighterJet')): continue
        up.append([i,round(b+.5,2)])
    print('up',len(up),[basemodel(REFS[i][1])[2] for i,d in up]); json.dump(dict(down=[[[int(x) for x in g],d] for c,g,d,dw,cg,s in DROP],up=up),open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/../fixes/fixes/world/things.json','w'),separators=(',',':'))
