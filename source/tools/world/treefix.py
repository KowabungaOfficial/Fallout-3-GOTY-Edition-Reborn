# treefix.py: puts the trees of trees.py that surely hang into things.json (all of the foot in the air, a place one can get to)
import pickle,sys,json,os; sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from scene import *
R=pickle.load(open('trees.pkl','rb')); P=__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/../fixes/fixes/world/things.json'; J=json.load(open(P))
# looked at in the game: not lowered, for these stand on something or are out of reach
OUT={0x02003719,0x020036b6,0x0100a474,0x0009ee8d,0x0004c91e,0x0007a078,0x000501f5}
new={i:round(m+5,2) for i,a,m,w in R if a>4 and i not in OUT and db.G[REFS[i][3]][-1].ed!='TestQAWorld'}
D=[[[i for i in g if i not in new],d] for g,d in J['down']]; J['down']=[x for x in D if x[0]]+[[[i],d] for i,d in new.items()]
if __name__=='__main__': json.dump(J,open(P,'w')); print(len(new),'trees')
