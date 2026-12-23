from fixlib import *
group('Scripts')
fix("Mothership Zeta: the two aliens that attack the survivors in the Engineering Core come from the side away from the player, as the script's own notes say; it never knew through which door the player came")
script('DLC05CoreSceneDoorScript',('set user to getActionRef','set user to getActionRef\nset mySelf to getSelf'))
fix("The Citadel's armory intercom stays silent once Knight Sergeant Durga is dead")
script('CitadelArmoryIntercomSCRIPT',('DialogueCitadel.KnightSergeantDurgaDead == 0','KnightSergeantDurgaREF.GetDead == 0'))
fix("The alien recharge station (Mothership Zeta) remembers which weapon the player held, also for the Atomizer, the Disintegrator and the Drone Cannon")
script('DLC05AlienTechFunctions',('elseif getEquipped DLC05WeapPistol == 1','elseif player.getEquipped DLC05WeapPistol == 1'),('elseif getEquipped DLC05WeapRifle == 1','elseif player.getEquipped DLC05WeapRifle == 1'),('elseif getEquipped DLC05WeapRobotCannon == 1','elseif player.getEquipped DLC05WeapRobotCannon == 1'))
