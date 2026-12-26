Fallout 3 GOTY Edition Reborn 1.13
==================================

Modern PC fixes and options for Fallout 3 (GOG, Game of the Year Edition,
version 1.7.0.3).

All settings are in the game, in its own Settings menu: Graphics, Detail,
Shadows, Effects, Picture, Camera, Controller and Extras are new pages next to
Gameplay, Display, Audio and Controls. They work with a controller, the
keyboard and the mouse.


INSTALL
-------
1. Copy d3d9.dll and the Fallout3Reborn folder next to Fallout3.exe.
2. Start the game as ever. Its launcher is skipped, the game starts straight
   away. To open the launcher (its Data Files switch add-ons on and off), hold
   Shift while you start it, or turn off Skip Launcher on the Camera page.
   Starting it again while the game runs brings the game back to the front.

None of the game's files is changed. The mod gives the engine its settings in
memory; Fallout.ini and FalloutPrefs.ini keep your own values. The mod's
settings are in Fallout3Reborn\Fallout3Reborn.ini.

UPDATES
  A few seconds after the start the mod asks GitHub for its newest version. When
  there is a newer one, the main menu asks you once per start:
    Yes               downloads it, puts it in place and starts the game again.
                      Your settings and saved games are not touched
    No                not now; it asks again at the next start
    Never Show Again  no more checks, until you turn on Update Check
                      (Settings, Extras)
  Nothing is downloaded before you say Yes. What was downloaded is compared
  with the checksum GitHub names, and when anything goes wrong everything stays
  as it was. Without a connection nothing happens. The only thing sent is the
  question itself, as any browser asks for that page.
  Versions up to 1.11 can not do this yet: copy the new one by hand once.

UNINSTALL
  Delete d3d9.dll and the Fallout3Reborn folder.


WHAT IT DOES
------------
Renderer
  - Vulkan through DXVK by default, with a switch back to DirectX 9
  - DirectX 9 on its own when there is no Vulkan 1.3 driver

Display
  - Any resolution up to 8K, ultrawide and super ultrawide: the world shows
    more at the sides, nothing is stretched, the HUD sits at the screen's
    edges (or in the middle 16:9: Camera page, Wide Screen HUD)
  - Aspect Ratio: the screen's own, or 4:3, 16:10, 16:9, 21:9, 32:9 with black
    bars
  - Fullscreen, borderless window or windowed; render scale 50 to 200%
  - A resolution of another shape than the screen's is shown in its own shape
  - Changes that need a new start make one: in the main menu the game closes
    and opens again when you leave the Settings; in a running game it asks when
    you close the pause menu, saves (always the same file, RebornRestart), and
    brings you back to the same place

Frame rate
  - The engine is given the real frame time, a fraction of a millisecond
    exact. It counted whole milliseconds from a clock with 15.6 ms steps (the
    game's well-known stutter) and slept to stay under 100 FPS
  - Its other timers slept until 10 ms had gone by, every frame. That held
    the game back at about 170 FPS on the PC this was made on. They get the
    real time too
  - Physics makes one step per frame of the frame's own length. Measured:
    walking is as fast at 230 FPS as at 60. A jump is as high at every rate as
    it is at 60, standing and running: 61.5 units from 30 to 520 FPS (it was
    59 to 64)
  - Water you can not see costs nothing any more: the engine drew the world a
    second time for its reflections and copied the picture for it, every frame
  - Limit: the screen's rate, 30 to 360, or none
  - For 240 FPS: V-Sync off, and Frame Rate Limit at 240 or None. Measured on
    a Radeon RX 9070 XT at 3840x2160, every setting as it comes, Vulkan, the
    average of one full turn on the spot:
      15 interiors, add-ons included              284 to 507
      Megaton, Paradise Falls, two places in the
        D.C. ruins, Adams Air Force Base          277 to 361
      8 places in the open Wasteland              200 to 306 (3 over 240)
      Point Lookout                               202
    DirectX 9 made 207 to 382 in the six places it was measured in. Render
    Scale at 90% gave the slowest place a sixth more (measured with 1.01).
    Since 1.13 the open land takes 3 to 6% more time for its finer grass and
    the shade at the foot of plants; rooms are as fast as before

Picture
  - Anti-aliasing before the HUD: TAA (the default; it follows the camera,
    people with their heads and hair, moving objects, the weapon, grass and
    leaves), Temporal SMAA (SMAA T2x), SMAA Low to Ultra, FXAA. TAA has a
    sharpness setting. Branches leave no trail and no bright rim when you
    walk or jump past them, grass stays calm, and rods and wires thinner
    than a pixel stand still instead of blinking
  - The MSAA the launcher had: 2x, 4x and 8x, with its options for
    transparency (leaves, hair, fences) and water. Ambient occlusion works
    with it on AMD's cards and with Vulkan
  - The game's own textures at their full size, nothing left out, all with the
    16x filter: distant land, distant trees and grass had to do without it.
    None is scaled up but the pictures that grass, leaves and twigs are cut out
    of (see Grass)
  - Grass: its blades are one to three dots wide in the game's pictures and
    looked like strings of lumps close up. The mod draws them anew on a grid
    four times as fine (leaves and twigs: twice), from the game's own pictures
    alone, no AI and no other textures. Their edges are even with every kind of
    anti-aliasing. It is done once, when a picture is first needed, and kept in
    Fallout3Reborn\cache (about 60 MB, may be deleted). fixGrass=0 in
    Fallout3Reborn.ini turns it off
  - Further objects, people, items, land, trees, grass and lights than the
    game's Ultra. At Maximum everything the engine has loaded is drawn, at any
    distance: trees with all their leaves, faces that look and blink, the
    finest land. Land and grass show a change after a few steps
  - Denser grass; more bullet holes and blood; water reflections of 2048 with
    everything in them
  - With Vulkan the depth is exact at any distance, so far away surfaces that
    lie close together are told apart
  - Shadows of up to 4096 with smoother edges, further, and for more people.
    On Radeon cards the engine kept the shadow map's distances in 8 bits:
    shadows came off what casts them and spots lay on lit walls. They get the
    32-bit kind now
  - Ambient occlusion (Shadows page, new to this game): corners, and the ground
    right next to things, are a little darker. Of plants only the foot gets it,
    and the ground around it, smoothed over the whole plant so that nothing
    flickers between the blades
  - Overall Look: one switch between the game's original look and the mod's

Menus
  - The letters and signs of the menus and the HUD are the game's own, drawn
    the way the game draws them, and so are the mod's own messages. Up to 1.12
    the mod smoothed the letters of the menus; that is gone
  - The pages of the Pip-Boy and the terminals have as many pixels as the
    screen is wide. They had 1280x720 on every screen, and at 3840x2160 the
    frames around the buttons were thinner than one of those pixels: parts of
    them were missing
  - The local map is drawn four times as fine: walls are lines now
  - The round buttons of the Pip-Boy: the lit one had a square of a lighter
    color around it (ambient occlusion took its glow for a solid plate), and
    the shadows painted below them were ragged arcs apart from the buttons.
    They are soft and start at the buttons (Effects page, Lighting Fixes)
  - Pip-Boy FOV (Camera page): 41 to 80, how large the Pip-Boy is on the
    screen. 47 as it comes, the game's own

Extras (a page of its own; every one can be turned off or changed there)
  - Sprint: hold Left Alt while you run, or LB on a controller. 40% faster, for
    action points (6 seconds with 75 of them), or free, or off. Not while you
    sneak, aim, carry too much or are out of breath. A short press on LB still
    changes the point of view
  - Loot List: what is in a container or on a body stands next to the
    crosshair. Activate takes the marked thing, held it takes everything, the
    mouse wheel or the d-pad goes through the list, and Reload (R, X on a
    controller) opens the game's own window (in a fight, weapon in hand, it
    reloads). Locked things, other people's property, places with a script
    behind them and pickpocketing open as ever. Off: everything as in the game
  - Photo Mode (F10): time stands still, the HUD is gone, the camera flies
    (mouse, W A S D, Space and Ctrl), tilts (Q, E) and zooms (wheel). Enter
    saves a PNG in Pictures\Fallout 3, T lets time go on, Esc ends it. A
    controller works too
  - Last Weapon (X): back to the weapon you held before
  - Timed Autosave: every 5 to 30 minutes, not in a fight, in the air or half
    dead (off as it comes)
  - Third Person View: the camera in the middle or closer behind the right or
    the left shoulder (Original as it comes)
  - Hit Marker (off as it comes)
  - Update Check (on as it comes): see UPDATES above

One switch each
  - Hit Blur: the blur when you are shot or something explodes near you
  - Drink/Rad Blur: the blur of alcohol, drugs, addiction and radiation
  - Motion blur, depth of field, bloom, eye adaptation, color grading, heat
    haze, sun glare, sun rays, blood on the screen, camera shake, ambient
    occlusion, dithering, idle camera
  - Light Shafts (Effects page): the beams of light painted at windows, holes
    in roofs and big lamps
  - Lamp Glow (Effects page): the glow painted around lamps
  - Picture page: Vignette, Film Grain, Chromatic Aberration, Halo Glow (a glow
    around lights), Lens Flare, Lens Dirt (dust on the glass that shows near
    lights), Lens Distortion (the bend of a wide lens; the HUD and the menus
    stay straight). All of them are the mod's own and off as they come
  - Head Bob (Camera page): the view going up and down with each step
  - Weapon Sway (Camera page): the hands and the weapon moving while you stand,
    walk, run and aim. Shots, reloading and blows look as ever
  - Color Tint: the color the game lays over each place (green in the
    Wasteland, brown in Megaton, blue in some metros)
  - Fog Outdoors: the fog of the distance, and the clouds of dust, whirlwinds
    and swamp gas that stand in the Wasteland
  - Fog Indoors: the fog in rooms, tunnels and caves, and the sheets of mist,
    clouds of dust and wisps of smoke in them. Real smoke and fire stay
  - Soft Highlights (Effects page, Off to 100%): sunlit ground turned white
    where the HDR light goes far over what a screen can show; this holds it
    back and the detail returns. 20% as it comes; Off is the game's own picture
  - Surface Shine (Effects page, 100% to Off): the bright specular glow on
    metal, stone and other objects. 20% as it comes, 100% is the game's own
  - Heat haze off leaves stealth fields as they are, so nobody turns
    invisible with it
  - Sun rays are the mod's own and off as it comes: the engine has a pass for
    them that Bethesda left unfinished
  - Sharpening, contrast, saturation, vibrance, gamma, warmth
  - Field of view 65 to 120, one for the hands and weapon (Weapon FOV, 45 to
    90: the higher, the further the weapon is from the screen), and one for the
    Pip-Boy

Controllers
  - Xbox, DualShock 4, DualSense, Switch Pro and most others (SDL 3)
  - Button pictures to match in the game's own style, everywhere it shows any
  - The prompts and menus follow what was used last, controller or keyboard,
    without the "controller has been disconnected" box
  - Every action can have another button: Controls, Action Mapping. The
    pictures follow
  - Look speed for each axis, stick response, dead zones, inverted camera,
    vibration strength, A and B swapped
  - Gyro aiming with DualShock 4, DualSense and Switch controllers: only while
    aiming or always (off as it comes), 0.25 to 6 times as far as you turn the
    controller; at 1.00 exactly as far. Gyro Space: Player Space, World Space,
    Local Yaw or Local Roll. It calibrates itself while the controller lies
    still, or with Calibrate Now. Tested with a made-up controller, for want of
    a real one
  - Fixed: the Pip-Boy's Items page had no Equip and Drop for a controller
    that came after the game was loaded

Fixes
  - Grass shimmered when you moved sideways. Two things of this mod did it.
    The ambient occlusion shades with a few samples and smooths them over
    neighbours at the same distance; in grass there are hardly any, so the
    noise stayed. And TAA took three in ten points of the grass anew in every
    frame. Both know grass now. Measured at one place in the Wasteland while
    strafing at 240 FPS: the fast flicker is half of what it was and the
    slow one about a quarter less, as calm as a picture with sixteen samples
    in every pixel. No change in speed
  - Blades of grass, twigs, bushes and distant trees fell apart into loose
    dots at their tips. The game cuts them out of a picture wherever it is
    more than half solid (grass), and their tips are fainter than that. Each
    point is measured against what is around it now, so they are whole to the
    tip, near by and far away (in memory, while the game reads the picture;
    fixGrass=0 in Fallout3Reborn.ini turns it off)
  - Holes in metal, concrete, fences, windows and litter had black rims with
    steps in them: their pictures are black where they are empty, and that
    black ran into the edges. It is taken out again (fixEdges=0 turns it off)
  - Whoever left deep water at once, by loading a saved game or by a journey,
    had a bare colour for a sky until the next bath: the game had hidden the
    sky under water and forgot to show it again. And with Fog Outdoors off,
    the water itself is as murky as it should be
  - Ghouls, people and other creatures seemed to stutter while they ran, most
    of all far away and at high frame rates. They get a new pose and place in
    every frame at any distance (measured up to 8,600 units away). But where a
    walk or a run starts over, the game's own animations slow down for a
    moment: a feral ghoul runs at 384 units a second and dropped to 137 at the
    end of each round, every two thirds of a second; running men dropped to
    three quarters of their speed, and quick steps back even went forward for
    a moment. Each
    round goes evenly into the next now. The way and the time of a round are
    the same (fixes in memory; steadyTime=0 in Fallout3Reborn.ini turns it off
    together with the even clock)
  - The game's calendar lost time at high frame rates. It adds each frame's
    share to a number that is too coarse for it: at 240 FPS the days passed a
    third too fast from day 8 on and stood still from day 32, at 120 FPS from
    day 64, at 60 FPS from day 128, except while you wait, sleep or travel.
    135 of the game's scripts wait for days to pass. It is exact now, at every
    rate
  - The clocks of the world's animations, of fights and of picture effects had
    the same mistake: hours into a session at 240 FPS they went 6% too slow or
    up to 88% too fast
  - With a slow clock (set timescale to 1 in the console) the game stood still
    for seconds each time hours had passed, and with timescale 0 it ran out of
    memory: everybody on patrol far away was moved for a whole day, stop by
    stop
  - Alt is a key like any other in the game: with a letter it made Windows
    beep, with the space bar it opened the window's menu and the game stood
    still
  - A rare crash while a place loads (once in more than a thousand loads). A
    second thread keeps the HUD going, and the first one should wait for it
    before it touches the HUD itself. With the two threads this mod sets
    (against the crashes on processors with many cores), that wait did nothing
    from soon after the start on. Now and then both threw the same fade of a
    text away, so its memory was given back twice, and the next part that
    asked for memory brought the game down. The wait works now, and the fades
    can only be changed by one at a time. Should anything else ever damage
    that memory, it is noticed, the memory is left alone, and the game goes on
  - Moving yourself far away with the console (player.setpos) could crash the
    game a moment later: it treated you like somebody far away for a frame
  - Blood that sprays from a lost limb falls in drops along its way, one a
    frame. At 240 FPS they all fell within 0.02 seconds, on one spot; it takes
    0.1 to 0.4 seconds now at every rate, as at 60 FPS
  - The sun shone from the north although it stands in the south. Ground,
    walls and people's shadows agree with it now
  - The shine on the weapon in your hands was worked out for an eye far away
  - The Pip-Boy's light left the ground dark where three other lights were
    near
  - The light that explosions, muzzle flashes and shots throw on their
    surroundings has the strength the game's data gives it. The engine left
    that number out: the light of most explosions was half as strong. (A small
    difference, the game's own flash covers most of it.)
    (Effects page, Lighting Fixes, turns these four off)
  - Each shot of yours took a list of everyone who had seen you into the saved
    game. The lists stay empty, and old saves lose theirs when they are loaded
  - Mistakes in the game's data, put right in memory: BB Gun, Rolling Pin,
    Fawkes' Gatling Laser and the sentry bots' laser never made a critical hit
    though they have damage for one; Grape, Berry and Orange Mentats never
    made addicted; the Nuka-Grenade's fire, the turrets' lasers and The
    Shocker did damage of the wrong kind
  - Quests, conversations, scripts, perks, items and places: 4,273 records of
    the game and its add-ons are put right while the game reads them. The list
    is in FIXES.txt. No cut content comes back. fixData=0 in
    Fallout3Reborn.ini turns it off
  - Armor that is repaired while you wear it, by yourself or by a trader,
    protects better at once. The number stayed as it was until you took the
    armor off and put it on again
  - The land and the places near you are loaded before the ones further away.
    What lies to the west or south could be taken for close by
  - People who are in each other's way turn aside equally fast at every frame
    rate. The engine counted frames
  - Turning vibration off while a controller vibrates stops it at once
  - With V-Sync two finished pictures wait instead of one (triple buffering)
  - Crashes: the engine's queue for work of its other threads could run over;
    the interface's lists were changed by two threads at once; resetting the
    controls after changing between controller and keyboard; the settings the
    engine needs on processors with many cores
  - The game could freeze in a loading screen for good. The thread that draws
    the loading picture asked for the time twice, and when it passed in between
    it slept for 49 days, and the game waited for it. The mistake is the
    game's; the mod's exact clock made it more likely up to version 1.05.
    That thread is written anew, and it takes turns with the rest of the game
    when it draws (seen in tests: one crash and one freeze in some 900 loads).
    The cause of the crash is known now: the loading picture and the game draw
    into the same place in memory, and one could put it away under the other's
    hands. Since version 1.06 they can not any more
  - A guard against a crash seen once in tests, when somebody changed his
    weapon while his place was left behind
  - Versions 1.01 to 1.03 crashed one or two loads after Grass Density was
    changed while playing: the engine makes the room for grass and shadows
    once, at the start. There is always enough of it now
  - Versions 1.01 to 1.03 called the game the wrong way for each copy of the
    autosave, which could have crashed it
  - Quitting ends the game at once instead of hanging
  - The title cards at the start can be skipped (option, off as it comes)
  - The mod itself held up the start by 0.4 seconds, and the loading pictures
    were drawn 20 times a second: it is 120 now
  - The main menu's LIVE and Downloads are gone, their services are too
  - The voices are decoded by the current Vorbis library (libvorbis 1.3.7)
    instead of the game's from 2007. Music and radio use Windows' own MP3
    decoder first, whatever codec packs are installed: some made the radio skip
  - The game can have 2048 files open instead of 512 (for many plugins)
  - The cursor stays on the game's screen: a click could land on another
    screen's window and send the game to the background
  - Intel graphics are shown to the game as a card it knows, as the usual fix
    for its crashes there does. Not tested, for want of such a computer
  - Backups of the last five saves: after every save, by hand, quick or auto,
    a copy is kept as Backup 1 (the newest) to Backup 5, with the save's name,
    in the game's own Load list. It is loaded like any other save. The copies
    of the autosave that versions 1.00 to 1.05 made count as backups now.
    (Camera page, Save Backups, turns this off)
  - Crash Guard (Camera page, on as it comes). Most crashes of this game are
    one and the same mistake: it goes on working with something that is gone
    by then, a person, a weapon, a line of a list. The guard steps in for just
    that moment. What is read there is nothing, what is written there goes
    nowhere, and the game goes on. A line on the screen tells you once; save
    under a new name then and restart the game soon. What happened stands in
    Fallout3Reborn.log. In a test that made parts of the game fail at random,
    it caught 257 crashes in one session before one came that it could not
    catch. It can not help when memory is damaged or used up, or when the
    graphics driver fails
  - Causes of crashes found with it and put right:
    - somebody is taken away by a script while he talks to you (the
      conversation ends now), while V.A.T.S. aims at him (it takes the next
      one), or just when his voice ends
    - a script runs in a place while the thing it belongs to is taken away
    - somebody comes back to life and is moved before he has a body
    - the movements of a thing are stopped that has none
    - a click on a line that is no longer in the Repair window or among the
      notes: repairing one thing after the other, fast
    - "activate" in the console for a thing that talks but is nobody
    - a dead creature lies in the water of a cave and is taken away: the
      water kept a list of its body's parts and went on asking for them
    - every save and autosave, once somebody had been turned to ash in a
      small place of The Pitt: the engine forgets that place behind you,
      and then did not know where the pile lies
    - a game is loaded (quickload) while you look at a pile of ash
  - New in 1.13, from this mod's sister for Fallout: New Vegas
    - Light rims around blades of grass: the game's pictures are a third
      brighter there. Each blade has its own color to its edge now
    - With MSAA the blades were half as wide again as they are
    - Whenever the game saved, one picture flashed without ambient occlusion:
      the game draws the world twice for it, and it went onto the first
    - The contact shadows of 1.08 to 1.12 are gone: they made black patches in
      the grass that flickered with every step
    - The rows, arrows and buttons of the mod's pages in the Settings menu stand
      in line, on every shape of screen, with the keyboard and with a controller
    - The film picture behind the pause menu ended in hard edges on 21:9 and
      32:9 screens
  - New in 1.12: mistakes that Fallout: New Vegas, two years later, makes with
    the same engine. Each was looked up in Fallout 3's own program; these are
    the ones it makes too.
    Crashes, freezes, memory:
    - Whoever crosses the land fast leaves things behind that wait to be
      deleted, 20 in each picture. Their list counts to 65,535 and then starts
      again with a small piece of memory: a crash. The longer the list, the
      more is deleted at a time now
    - The game stood still for good when the next squares of land were due
      while an earlier one had just been read
    - Two threads let go of the same loaded piece (a texture's owner), or used
      the list of loaded textures at once, or took the editor's marks out of
      two models at once
    - A texture file that was loaded in two sizes left a line in that list
      that pointed at memory given back
    - A person or a dress that went away while it waited for the graphics
      card was read from memory that belonged to others by then
    - Textures were thrown away while the loading picture was drawn: each
      thread waited for the other
    - Most of what the game needs comes from one piece of 200 MB. When it was
      full, all textures were searched before each new block, and places took
      longer and longer to load. It is 255 MB, and the search is made once in
      three seconds as long as there is room elsewhere
    - The one who talks to you, or with whom somebody else talks, is taken out
      of the game altogether: the conversation ends
    - The Pip-Boy was put on while it was being put on, over and over
    - Font files longer than the game's own (from mods) and long menu files
      wrote over what lay behind their room
    - Things asked although they are not there: what is in the way while a
      place is being loaded, the ground somebody lands on, who owns what is
      stolen, movements whose body is gone, people far away
    - Who comes off the list of targets in V.A.T.S. was looked at once more
      after his place in it had been given back (found in these tests)
    Playing:
    - What a creature's resistance is raised or lowered by counted twice: 20
      more were 40
    - Hits of the Gauss Rifle (Operation: Anchorage) in V.A.T.S. counted
      neither the critical damage nor the head
    - Explosions did nothing to creatures that had come back to life
    What is seen:
    - Shadows of small, leaping and flying creatures were cut off, faded or
      went out
    - The weapon in the sights trembled a little far from the middle of the
      map
    - A muzzle flash left its light in the scene, turned down to nothing, where
      it took the place of a real one
    - Ambient occlusion works with MSAA in third person
    - Grass: what is behind you stays, bare spots are not tried again and again,
      and while you walk new grass comes bit by bit. Turning around costs a
      third of the time it did (grassSteady=0 in Fallout3Reborn.ini turns it
      off)
    - The game's clock gets the mean of the last 16 frames: with V-Sync the
      frames begin unevenly although they are shown evenly. And screens that
      run at two rates in turns (120 and 240 Hz) get evenly spaced pictures
  - Where people come back some days after their death, the piles of ash and
    goo they had become stayed on the ground for good, one more with every
    death by an energy weapon, and opening one led to the living. A pile goes
    when its owner returns; in old saves they go on the next return, too
  - More than 32,767 caps or rounds dropped at once came back as fewer: a pile
    counts no further than that. They fall in several piles
  - The game did not start ("Bad Adapter Number") when its settings still named
    a second screen that is gone
  - Windows 11: since the update KB5124010 games that play MP3 music through
    DirectShow can crash on Windows' own AC-3 decoder. The mod keeps it out of
    the game, which has no use for it
  - No mouse acceleration; the menus' cursor is as fast up and down as to the
    sides
  - Radios and other muffled sounds are not made quieter on top (Audio page,
    Full Radio Volume)


NOT IN THIS GAME
----------------
  - Fallout 3 has no screen-space reflections, lens dirt, lens flare, chromatic
    aberration or vignette of its own (all but the first are the mod's)
  - The glow of the HUD is painted into its pictures and letters: there is
    nothing to switch off
  - Its camera does not turn back behind the player by itself, and it has no
    filmed cutscenes: conversations use their own zoom, which the field of
    view setting leaves alone


KNOWN LIMITS
------------
  - Lakes and rivers close by and the widest views of the Wasteland are the
    slowest places: 200 to 240 FPS at 4K on the PC it was made on
  - The main menu's background picture stays 16:9 on wider screens
  - Graphics cards count MSAA by the pixel: 8x at 4K took a third of the frame
    rate in Megaton (140 instead of 212 FPS at 4x)


TROUBLESHOOTING
---------------
  - Fallout3Reborn\Fallout3Reborn.log says what the mod did
  - To start over, delete Fallout3Reborn\Fallout3Reborn.ini
  - The frame rate stays at the screen's rate with V-Sync off: look for a
    forced V-Sync in the graphics driver's own program (Adrenalin: Wait for
    Vertical Refresh)
  - Other d3d9.dll mods (ENB, a separate DXVK) can not be used together with
    this one


LICENCES
--------
The mod is released under the MIT licence. It contains DXVK (zlib licence), SDL
3 (zlib), MinHook (BSD 2-clause), Dear ImGui (MIT), SMAA (MIT), libogg and
libvorbis (BSD 3-clause), zlib-ng (zlib), GamepadMotionHelpers (MIT), the
sharpening of FidelityFX CAS (MIT) and the controller layouts of
SDL_GameControllerDB (zlib). Their licences are in the licenses folder.

Fallout 3 is (c) Bethesda Softworks.
