from fixlib import *
# found by comparing the edges of all neighboring squares of land (tools/world/seams.py)
group('World')
_l=world('land.json')
fix("The land has no cracks any more where two squares of it did not meet: %d corners in %d squares of the Wasteland"%(sum(len(p) for i,x,y,p in _l),len(_l)))
for i,x,y,p in _l: land(i,p)
