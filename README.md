# Fallout 3 GOTY Edition Reborn

Fallout 3 (GOG, Game of the Year Edition, 1.7.0.3) on modern PCs: Vulkan through DXVK, 4K, 8K and ultrawide, 30 to 240 fps and more at the right game speed, a FOV slider up to 120, render scale, a new TAA, Temporal SMAA, SMAA and the game's MSAA, ambient occlusion, smooth grass, sharper and further shadows, longer draw distances, one switch for every effect, sprinting, a loot list, a photo mode, eight new pages inside the game's own Settings menu, support for almost every controller with button prompts to match and gyro aiming, backups of the last five saves, updates from inside the game, and fixes for its crashes, its stutter, more than 70 mistakes in its quests, conversations, perks and items, and thousands in its world: cracks in the land, things in the air, broken walking paths.

> [!WARNING]
> Claude was used to do a lot of this work.
>
> I just provide files and give it the vision.

The mod is `d3d9.dll`, which sits next to the game, plus the `Fallout3Reborn` folder (DXVK for Vulkan, the controller layouts, the button pictures, the fixes for the game's data and the readme). None of the game's files is changed.


Installation
-------

1. Download the zip from the latest release on the [Releases](../../releases).
2. Copy `d3d9.dll` and the `Fallout3Reborn` folder to the game directory next to `Fallout3.exe`.
3. Start the game as ever. Its launcher is skipped (hold Shift to open it, for its Data Files).

From version 1.12 on the mod updates itself: a few seconds after the start it looks at this page, and when there is a newer version the main menu asks once per start, with both version numbers: Yes, No or Never Show Again. Yes downloads the ZIP from the latest release, checks it, puts it in place and starts the game again; settings and saved games stay as they are. Nothing is downloaded before you say Yes. The switch is Update Check on the Extras page. (From 1.11 or older, copy the new version by hand once.)

To uninstall, delete `d3d9.dll` and the `Fallout3Reborn` folder.


Features
-------

- **Vulkan (DXVK):** on by default, with a switch back to DirectX 9, which is also used on its own when there is no Vulkan 1.3 driver.
- **Resolution and view:** any resolution, ultrawide and super ultrawide without stretching, the HUD at the screen's edges or in the middle. Aspect ratios from 4:3 to 32:9 on any screen, with black bars. Fullscreen, borderless window or windowed, render scale from 50 to 200%.
- **Frame rate:** the engine is given the real frame time and makes one physics step per frame. Walking is as fast at 230 fps as at 60, jumps are the same height at every rate (61.5 units from 30 to 520 fps, standing and running; without the correction 59 to 64).
- **Anti-aliasing:** TAA (the default), Temporal SMAA, SMAA (Low to Ultra), FXAA, all drawn before the HUD, or the MSAA the launcher had (2x, 4x, 8x, with its options for transparency and water). TAA follows the camera, people with their heads and hair, moving objects, the weapon, grass and leaves, and has a sharpness setting. Branches leave no trail and no bright rim when you walk or jump past them, grass stays calm when you walk or strafe past it, and rods and wires thinner than a pixel stand still instead of blinking.
- **Shadows:** up to 4096, smoother edges, further and for more people. On Radeon cards they get the 32-bit shadow map the engine gave to GeForce cards only.
- **Ambient occlusion**, new to this game: corners, and the ground right next to stones, walls, fences and people, are a little darker. Of plants only the foot gets it, and the ground around it: reckoned from single blades it was a crowd of dark dots, so it is smoothed over the whole plant. The contact shadows of 1.08 to 1.12 are gone since 1.13: they made black patches in the grass. Sun rays are there too (off as it comes).
- **Grass** is smooth. In the game's pictures a blade is one to three dots wide, a string of lumps with a light rim. The mod draws the blades anew on a grid four times as fine (leaves and twigs: twice), from the game's own pictures alone, no AI and no other textures, and their edges are even with every kind of anti-aliasing. It is done once and kept in `Fallout3Reborn\cache` (about 60 MB, may be deleted). `fixGrass=0` in `Fallout3Reborn.ini` turns it off.
- **Sprint:** hold Left Alt while running, or LB on a controller. 40% faster for action points, or free, or off.
- **Loot list:** what is in a container or on a body stands next to the crosshair. Activate takes the marked thing (held: everything), the wheel or the d-pad goes through the list, Reload opens the game's own window (in a fight it reloads). Locked, owned and scripted things open as ever.
- **Menus and HUD:** their letters and signs are the game's own, drawn the way the game draws them, and so are the mod's own messages. The mod does not upscale them. The Pip-Boy's and the terminals' pages have as many pixels as the screen is wide (they had 1280), so the thin frames around their buttons are whole, and the local map is drawn four times as fine. The Pip-Boy has a field of view of its own.
- **Photo mode** (F10): time stands still, the HUD is gone, the camera flies, tilts and zooms, Enter saves a PNG in Pictures\Fallout 3.
- **More extras,** each with its own switch: back to the last weapon (X), autosaves by the clock, the third-person camera in the middle or behind either shoulder, and a hit marker.
- **Gyro aiming** with DualShock 4, DualSense and Switch controllers: only while aiming or always, in player space, world space, local yaw or local roll. At 1.00 you turn exactly as far as the controller. It calibrates itself, or with Calibrate Now.
- **Draw distances** beyond Ultra for objects, people, items, land, trees, grass and lights. At Maximum everything the engine has loaded is drawn, at any distance: trees with all their leaves, faces that look and blink, the finest land. Denser grass, more bullet holes and blood, better water reflections.
- **Textures** are the game's own at their full size, with nothing left out and nothing scaled up but the pictures that grass, leaves and twigs are cut out of, and all of the world gets the 16x filter: distant land, distant trees and grass had to do without. The depth is exact at any distance (Vulkan), so far away surfaces that lie close together are told apart. Blades of grass, twigs and distant trees hold together to their tips (their pictures broke up into loose dots there), and holes in metal, concrete, fences and litter have clean edges without black rims. Both are done in memory while the game runs; no file is changed.
- **One switch each:** motion blur, depth of field, the blur of hits, the blur of drinks, drugs and radiation, bloom, eye adaptation, color grading, the color tint of each place (green, brown, blue), fog outdoors and indoors with its clouds of dust, mist and swamp gas, light shafts, the glow around lamps, heat haze, sun glare, sun rays, blood on the screen, camera shake, ambient occlusion, vignette, film grain, chromatic aberration, halo glow, lens flare, lens dirt, lens distortion, dithering, the head bob, the weapon's sway and the idle camera, plus sharpening, contrast, saturation, vibrance, gamma and warmth.
- **Bright ground and shiny textures:** Soft Highlights brings back the detail where sunlit ground turns white (the HDR light goes far over what a screen can show), and Surface Shine turns down or off the bright specular glow on objects. Both are at 20% as it comes; 0% and 100% are the game's own look.
- **Overall look:** one switch between the game's original look and the mod's improved one.
- **Controllers:** Xbox, DualShock 4, DualSense, Switch Pro and most others, with their own button pictures in the game's style. The prompts follow what was used last, controller or keyboard. Every action can have another button (Controls, Action Mapping).
- **Backups of the last five saves,** made by themselves after every save, by hand, quick or auto. They are in the game's own Load list as Backup 1 (the newest) to Backup 5.
- **Crash guard:** most crashes of this game are one mistake, it goes on working with something that is gone by then. The guard steps in for that moment: what is read there is nothing, what is written there goes nowhere, and the game goes on. A line on the screen tells you once, so you can save under a new name and restart. In a test that made parts of the game fail at random it caught 257 crashes in one session before one it could not catch. It can not help when memory is damaged or used up, or when the graphics driver fails.
- **Starting:** straight into the game without the launcher, 0.4 seconds sooner than version 1.02, with loading pictures at 120 fps instead of 20. The main menu has no LIVE and Downloads entries. Changes that need a new start make one: from the main menu by itself, in a running game after a question, with a save that brings you back to the same place.
- **The calendar:** the game adds each frame's share of time to a number that is too coarse for it. At 240 fps the days passed a third too fast from day 8 on and stood still from day 32 (at 120 fps from day 64, at 60 from day 128), except while waiting, sleeping and travelling, and 135 of the game's scripts wait for days to pass. It is exact now at every frame rate, and so are the clocks of the world's animations and of fights, which drifted after hours of play.
- **Animations:** where a walk or a run starts over, the game's own animations slow down for a moment: a feral ghoul runs at 384 units a second and dropped to 137 at the end of every round, every two thirds of a second, running men to three quarters of their speed. That looks like a low frame rate, near and far. Each round goes evenly into the next one now.
- **Light:** the sun shone from the north although it stands in the south; ground, walls and people's shadows now agree with it. The weapon in the hands shines the way it should, and the Pip-Boy's light reaches the ground next to other lights, too. The light that explosions, muzzle flashes and shots throw on their surroundings has the strength the game's data gives it (the engine left that number out; a small difference). One switch turns these off (Effects, Lighting Fixes).
- **Saved games:** each of the player's shots took a list of everyone who had seen him into the save. The lists stay empty now, and old saves lose theirs when they are loaded.
- **Mistakes in the game's data:** four weapons that never made a critical hit though they have damage for one (BB Gun, Rolling Pin, Fawkes' Gatling Laser, the sentry bots' laser), Mentats with flavors that never made addicted, and damage of the wrong kind (Nuka-Grenade, turrets' lasers, The Shocker). In memory only: no plugin, no file is changed.
- **Quests, conversations, perks and items:** 603 records of the game and its add-ons are put right while the game reads them. Conversations that broke off for a woman or a man, answers that asked the wrong person for skill, karma or caps, lines that could never be heard, quest goals without markers, Point Lookout's perks that did nothing or too much, a Tesla Cannon that could not be repaired, 264 things that stood one inside the other, and spelling. No cut content comes back. The whole list is in [FIXES.txt](Fallout3Reborn/FIXES.txt).
- **The world:** the cracks between squares of the Wasteland's land are closed, 1,704 things that hung in the air stand on the ground, the floor or the table (cars, trees, chairs, tins), 37 things to pick up came out of the ground, and people's walking paths have 1,774 links they were missing.
- **The engine's own mistakes, once more:** this mod's sister for Fallout: New Vegas, which runs on a later version of the same engine, found many. Each was looked up in Fallout 3's own code, and those it makes too are put right. A crash when more than 65,535 things wait to be deleted (a fast journey across the land), a freeze when the next squares of land are due, memory that two threads gave back at once, models read by the graphics card after they were gone, textures searched before every block of memory once the game's own 200 MB were full (255 MB now), talks with somebody who is taken away, and things asked about nobody. Creatures' resistance counted twice (20 more were 40), the Gauss Rifle's critical hits in V.A.T.S. counted for nothing, explosions did nothing to creatures that had come back to life. Shadows of small, leaping and flying creatures are whole, ambient occlusion works with MSAA in third person, and turning around in grass costs a third of the time.
- **Fixes:** a freeze and a crash in the loading screen, stutter from the engine's clock, timers that held it back at about 170 fps, crashes on processors with many cores and between its threads, a rare crash while a place loads (two threads that threw away the same part of the HUD), a crash after `player.setpos` in the console, the hang when quitting, a sky without clouds and sun after leaving deep water by a saved game or a journey, no Equip and Drop in the Pip-Boy for a controller that came later, crashes when a script takes somebody away while he talks to you, while V.A.T.S. aims at him or just when his voice ends, when the thing a script belongs to is taken away, when somebody comes back to life and is moved before he has a body, when things are repaired one after the other, fast, after a dead creature in the water of a cave is taken away, a crash in every save and autosave after somebody had been turned to ash in a small place of The Pitt, a crash when a game is loaded while you look at a pile of ash, piles of ash and goo that stayed for good when their owners had long come back, more than 32,767 caps dropped at once that came back as fewer, "Bad Adapter Number" at the start after a second screen was unplugged, crashes on Windows 11's own AC-3 decoder since the update KB5124010, uneven menu cursor, mouse acceleration, quiet radios and museum voices, clicks on another screen that sent the game to the background, room for 2048 open files instead of 512 (many plugins), armor that protected better only after it was taken off and put on again when it had been repaired, places further away that were loaded before the near ones, people who turned aside for each other four times as fast at 240 fps, blood from a wound that fell all at once at 240 fps, a game that stood still or ran out of memory with a slow clock (timescale 1 or 0), Alt that beeped and opened the window's menu, title cards skipped (option). The voices are decoded by the current Vorbis library, music and radio by Windows' own MP3 decoder whatever codec packs are installed, and Intel graphics are shown to the game as a card it knows (made after the usual fix, not tested on Intel graphics).

Where the options are
-------

In the game: Settings, in the main menu or the pause menu.

| Page | Options |
| --- | --- |
| Graphics | Resolution, display mode, aspect ratio, render scale, renderer, V-Sync, frame rate limit, anti-aliasing, MSAA transparency and water, TAA sharpness, TAA with SMAA, texture filter, frame rate counter, overall look |
| Detail | Distances for objects, characters, items, land, trees, grass and lights, grass density, bullet holes and blood, water |
| Shadows | Shadows, detail, edges, distance, count, self-shadows, tree shadows, ambient occlusion and its strength |
| Effects | Motion blur, depth of field, hit blur, drink and radiation blur, bloom, soft highlights, surface shine, eye adaptation, color tint, color grading, fog outdoors, fog indoors, light shafts, lamp glow, heat haze, sun glare, sun rays, blood on screen, camera shake, lighting fixes |
| Picture | Sharpening, vignette, film grain, chromatic aberration, halo glow, lens flare, lens dirt, lens distortion, contrast, saturation, vibrance, gamma, warmth, dithering |
| Camera | Field of view, weapon FOV (55 to 90 moves the weapon away from the screen), Pip-Boy FOV, head bob, weapon sway, idle camera, wide screen HUD, skip title cards, skip launcher, save backups, crash guard, mouse acceleration |
| Controller | Button pictures, follow last used, look speeds, stick response, dead zones, inverted look, gyro aiming, its speed, space and calibration, vibration, swap A and B, PlayStation and Switch pads |
| Extras | Sprint, its key and speed, controller sprint, loot list, photo mode key, last weapon key, timed autosave, third person view, hit marker, update check |
| Audio (the game's) | Full radio volume |


Building
-------

See [source/BUILDING.txt](source/BUILDING.txt). In short, with MinGW-w64 (`i686-w64-mingw32-g++`):

```
cd source
./get-deps.sh
./build.sh
```


Credits
-------

- [DXVK](https://github.com/doitsujin/dxvk) (zlib licence), [Dear ImGui](https://github.com/ocornut/imgui) (MIT), [SDL 3](https://www.libsdl.org/) (zlib licence), [MinHook](https://github.com/TsudaKageyu/minhook) (BSD 2-clause), [libogg](https://github.com/xiph/ogg) and [libvorbis](https://github.com/xiph/vorbis) (BSD 3-clause), [zlib-ng](https://github.com/zlib-ng/zlib-ng) (zlib licence), [SMAA](https://github.com/iryoku/smaa) (MIT), [GamepadMotionHelpers](https://github.com/JibbSmart/GamepadMotionHelpers) (MIT), the sharpening of [FidelityFX CAS](https://github.com/GPUOpen-Effects/FidelityFX-CAS) (MIT), and the controller layouts of [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB) (zlib licence). Their licences are in `Fallout3Reborn/licenses`.

Fallout 3 GOTY Edition Reborn is released under the MIT licence. Fallout 3 is © Bethesda Softworks.
