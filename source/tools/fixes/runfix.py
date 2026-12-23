import sys,glob,os,importlib.util,traceback
sys.path.insert(0,__import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import fixlib
def run():
    err=0
    for f in sorted(glob.glob(os.path.join(os.path.dirname(os.path.abspath(__file__)),'fixes','f*.py'))):
        src=open(f).read(); g={'__name__':'fix'}
        # every line on its own, so that one wrong line does not hide the others
        import ast
        for node in ast.parse(src).body:
            try: exec(compile(ast.Module([node],[]),f,'exec'),g)
            except fixlib.Bad as e: err+=1; print('%s:%d %s'%(os.path.basename(f),node.lineno,str(e)[:400]))
            except Exception as e: err+=1; print('%s:%d'%(os.path.basename(f),node.lineno)); traceback.print_exc(limit=-2)
    return err
if __name__=='__main__':
    e=run(); ch=[k for k,s in fixlib.NEW.items() if [list(x) for x in s]!=[[a,b] for a,b in next(r for r in fixlib.db.G[k[1]] if r.f==k[0]).S] or k in fixlib.FLAGS]
    print(len(ch),'records changed,',len(fixlib.LOG),'entries,',e,'wrong',dict(fixlib.CNT))
