from fixlib import *
# found by letting every thing down onto what is under it, with the shapes of the models themselves (tools/world)
group('World')
_t=world('things.json'); _k=collections.Counter(last(last(i).ref(last(i).get('NAME'))).ty for g,d in _t['down'] for i in g)
fix("%d things that hung in the air stand on the ground, the floor or the table: %d pieces of clutter, %d cars, barrels and other loose things, %d chairs, benches and beds, %d boxes and lockers, %d papers, trees, rocks and other fixed things"%(sum(_k.values()),sum(_k[t] for t in('MISC','ALCH','AMMO','BOOK','ARMO','WEAP')),_k['MSTT']+_k['LIGH'],_k['FURN'],_k['CONT'],sum(v for t,v in _k.items() if t not in('MISC','ALCH','AMMO','BOOK','ARMO','WEAP','MSTT','LIGH','FURN','CONT'))))
for g,d in _t['down']:
    for i in g: shift(i,-d)
fix("%d things to pick up that lay under the ground or inside a table can be seen and taken, among them a laser rifle, a hunting rifle, a 10mm pistol and a recon helmet"%len(_t['up']))
for i,d in _t['up']: shift(i,d)
