from fixlib import *
group('Text')
fix('Spelling and grammar in subtitles, names, notes, terminals and messages')
T="""
0009ebc2|accomodate|accommodate
000caa3b|acheive|achieve
00063bba|Allegience|Allegiance
0002c870|Appication|Application
0200108c|Aquire|Acquire
04008493|candiate|candidate
0009596b|citzens|citizens
00025fcb|civilzation|civilization
000abf5e|concotion|concoction
000abf5e|positivley|positively
000a6123|crator|crater
0001f0fc|daugher|daughter
0003a892|dirting out|drying out
000acd1f|disconneting|disconnecting
00028697|discernable|discernible
03004c67|Anomoly|Anomaly
0003d320|Buisiness|Business
0007f47b|Bulter|Butler
000311cc|Chandellier|Chandelier
030081e2|Conatiner|Container
000cb589|Consierge|Concierge
000cb588|Consierge|Concierge
000cb590|Consierge|Concierge
03003070|Emiiter|Emitter
0001ce7c|Helpling|Helping
0007ce57|Seagrave Holme's|Seagrave Holmes'
000a1beb|Seagrave Holme's|Seagrave Holmes'
00044af6|Imolation|Immolation
000c9a04|Inpenetrable|Impenetrable
0004f484|Insructions|Instructions
04006ab3|Liason|Liaison
000384b5|llike|like
000b22bf|Machievellian|Machiavellian
000035e5|Maintenence|Maintenance
000b16d3|Maintenence|Maintenance
000ab802|Maintenence|Maintenance
0200a939|Maintenence|Maintenance
0006e769|morhpine|morphine
000c7ab2|nourshing|nourishing
000456bb|Perhap's|Perhaps
03005326|perimiter|perimeter
0001708d|Roy Phillps|Roy Phillips
0400e755|New Plauge|New Plague
000388cc|Fusion Pluse Charge|Fusion Pulse Charge
000388cb|Fusion Pluse Charge|Fusion Pulse Charge
00000453|Posion|Poison
000b9da2|Joe Poter's|Joe Porter's
0002848d|Progam|Program
0005ad23|projvects|projects
0005b340|Reasearch|Research
0002c854|recind|rescind
05006315|Recyling|Recycling
0007675c|regretable|regrettable
0100c527|Resconstructed|Reconstructed
0100c526|Resconstructed|Reconstructed
0100c525|Resconstructed|Reconstructed
0100c524|Resconstructed|Reconstructed
0009551c|Rstrained|Restrained
0400e0b4|Rstrained|Restrained
000ac3d3|Sargeant|Sergeant
000ac3d2|Sargeant|Sergeant
000ac3d1|Sargeant|Sergeant
00045330|Rad-Scorpian|Radscorpion
0009595e|Secruity|Security
0003e883|Secuity|Security
030064d6|Sentinal|Sentinel
0002e35b|sweeheart|sweetheart
000bafb6|unforseen|unforeseen
000c49b2|utilitze|utilize
000c49b3|utilitze|utilize
000a6ff7|Utitlity|Utility
0400c2b5|visbility|visibility
05009a07|Cincinatti|Cincinnati
00020f93|Womens Restroom|Women's Restroom
0004578d|Everythings fine|Everything's fine
00024d1b|flesh aint so|flesh ain't so
000c6da9|on the the wrought|on the wrought
000c49a1|free free to take|feel free to take
000bd6a6|a bad a accomplishment|a bad accomplishment
00075899|be sure an visit|be sure and visit
0100c068|of a inter-continental|of an inter-continental
0400d976|with our our parent|with our parent
0500ab88|far to much|far too much
000192b1|lets get you|let's get you
0002001c|lets get you|let's get you
00028d88|ones who who went|ones who went
00021463|use you're help|use your help
00022c9e|has it's haves and have nots|has its haves and have-nots
00023a02|and and expertise|and expertise
000c09b3|a ignorant savage|an ignorant savage
000295c9|Not all all, he|Not at all, he
0002b93a|Give to to Donovan|Give it to Donovan
0002cd42|Lets get out|Let's get out
0002dcf3|staying staying alive|staying alive
00025916|see what what I|see what I
000453f2|I've had too kill far to many|I've had to kill far too many
0004540f|have to be be creative|have to be creative
0004f7b8|Its located in Vault 92|It's located in Vault 92
0005c94e|with it's head|with its head
00083904|not to far from|not too far from
000a6f5b|lets just say|let's just say
000a6f69|lets just say|let's just say
020054e8|with with those|with those
020073c8|what is is, newbie|what is it, newbie
03006b27|assume your dead|assume you're dead
04008443|useful to to a|useful to a
0400b843|who's side is he|whose side is he
0007ac6f|the the afterlife|the afterlife
000cbb53|unless it it rearmed|unless it is rearmed
0009d95f|the the broken|the broken
000506cf|the the broken|the broken
00038896|is is not high|is not high
00038888|is is not high|is not high
"""
for l in T.strip().split('\n'):
    a,o,n=l.split('|'); t(a,o,n)
