from fixlib import *
import dup
group('World')
_d=[(r,b) for r,b in dup.find({'STAT','SCOL','MSTT','MISC','ALCH','AMMO','CONT','FURN','TREE','IDLM','WEAP','ARMO','BOOK','NOTE'}) if not (b.ed or '').startswith(('FX','FakeFog','DLC04WaterPlane','DLC04FX','DLC05FX'))]
fix("%d things that stood twice at exactly the same place, one inside the other (walls, rocks, rubble, clutter, furniture), are there once"%len(_d))
for r,b in _d: flags(r.id,set=0x800)
