from fixlib import *
group('Scripts')
fix("The ants of one chance meeting in the wasteland grow at the same speed at every frame rate; their script made them bigger by a fixed bit each frame")
script('FFER02AntSCRIPT',('set myScale to myScale + .002','set myScale to myScale + 0.12 * GetSecondsPassed\n\t\t\tif myScale > targetScale\n\t\t\t\tset myScale to targetScale\n\t\t\tendif'))
fix("Places on Mothership Zeta that give the player away do so every 0.8 seconds, whatever the frame rate; their script counted frames")
script('DLC05TriggerCreateDetectionEventSCRIPT',('int delay','float wait'),('if delay < 1','if wait <= 0'),('set delay to 50','set wait to 0.83'),('set delay to delay - 1','set wait to wait - GetSecondsPassed'))
