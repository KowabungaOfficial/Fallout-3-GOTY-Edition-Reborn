# Fallout 3 GOTY Edition Reborn

Fallout 3 (GOG, Game of the Year Edition, 1.7.0.3) on modern PCs: Vulkan through DXVK, 4K, 8K and ultrawide, 30 to 240 fps and more at the right game speed, a FOV slider up to 120, render scale, a new TAA, Temporal SMAA, SMAA and the game's MSAA, ambient occlusion, sharper and further shadows, longer draw distances, seven new pages inside the game's own Settings menu, support for almost every controller with button prompts to match, copies of the autosave, and fixes for its crashes and its stutter.

> [!WARNING]
> Claude was used to do a lot of this work.
>
> I just provide files and give it the vision.

The mod is `d3d9.dll`, which sits next to the game, plus the `Fallout3Reborn` folder (DXVK for Vulkan, the controller layouts, the button pictures and the readme). None of the game's files is changed.


Installation
-------

1. Download the zip from the latest release on the [Releases](../../releases).
2. Copy `d3d9.dll` and the `Fallout3Reborn` folder to the game directory next to `Fallout3.exe`.
3. Start the game as ever. Its launcher is skipped (hold Shift to open it, for its Data Files).

To uninstall, delete `d3d9.dll` and the `Fallout3Reborn` folder.


Features
-------

- **Vulkan (DXVK):** on by default, with a switch back to DirectX 9, which is also used on its own when there is no Vulkan 1.3 driver.
- **Resolution and view:** any resolution, ultrawide and super ultrawide without stretching, the HUD at the screen's edges or in the middle. Fullscreen, borderless window or windowed, render scale from 50 to 200%.
- **Frame rate:** the engine is given the real frame time and makes one physics step per frame. Walking is as fast at 230 fps as at 60, jumps are the same height within 8% from 30 to 450 fps. See [240 fps](#240-fps).
- **Anti-aliasing:** TAA (the default), Temporal SMAA, SMAA (Low to Ultra), FXAA, all drawn before the HUD, or the MSAA the launcher had (2x, 4x, 8x, with its options for transparency and water). TAA follows the camera, people with their heads and hair, moving objects, the weapon, grass and leaves, and has a sharpness setting.
- **Shadows:** up to 4096, smoother edges, further and for more people. On Radeon cards they get the 32-bit shadow map the engine gave to GeForce cards only.
- **Ambient occlusion**, new to this game, and sun rays (off as it comes).
- **Draw distances** beyond Ultra for objects, people, items, land, trees, grass and lights. At Maximum everything the engine has loaded is drawn, at any distance: trees with all their leaves, faces that look and blink, the finest land. Denser grass, more bullet holes and blood, better water reflections.
- **Textures** are the game's own at their full size, with nothing left out and nothing scaled up, and all of the world gets the 16x filter: distant land, distant trees and grass had to do without. The depth is exact at any distance (Vulkan), so far away surfaces that lie close together are told apart.
- **One switch each:** motion blur, depth of field, the blur of hits, the blur of drinks, drugs and radiation, bloom, eye adaptation, color grading, the color tint of each place (green, brown, blue), fog outdoors, fog and mist indoors, heat haze, sun glare, sun rays, blood on the screen, camera shake, ambient occlusion, vignette, film grain, chromatic aberration, dithering and the idle camera, plus sharpening, contrast, saturation, vibrance, gamma and warmth.
- **Bright ground and shiny textures:** Soft Highlights brings back the detail where sunlit ground turns white (the HDR light goes far over what a screen can show), and Surface Shine turns down or off the bright specular glow on objects. Both are at 20% as it comes; 0% and 100% are the game's own look.
- **Overall look:** one switch between the game's original look and the mod's improved one.
- **Controllers:** Xbox, DualShock 4, DualSense, Switch Pro and most others, with their own button pictures in the game's style. The prompts follow what was used last, controller or keyboard. Every action can have another button (Controls, Action Mapping).
- **Copies of the autosave:** the two before the current one are kept and are in the game's own Load list.
- **Starting:** straight into the game without the launcher, 0.4 seconds sooner than version 1.02, with loading pictures at 120 fps instead of 20. The main menu has no LIVE and Downloads entries. Changes that need a new start make one: from the main menu by itself, in a running game after a question, with a save that brings you back to the same place.
- **Light:** the sun shone from the north although it stands in the south; ground, walls and people's shadows now agree with it. The weapon in the hands shines the way it should, and the Pip-Boy's light reaches the ground next to other lights, too. One switch turns these off (Effects, Lighting Fixes).
- **Saved games:** each of the player's shots took a list of everyone who had seen him into the save. The lists stay empty now, and old saves lose theirs when they are loaded.
- **Mistakes in the game's data:** four weapons that never made a critical hit though they have damage for one (BB Gun, Rolling Pin, Fawkes' Gatling Laser, the sentry bots' laser), Mentats with flavors that never made addicted, and damage of the wrong kind (Nuka-Grenade, turrets' lasers, The Shocker). In memory only: no plugin, no file is changed.
- **Fixes:** stutter from the engine's clock, timers that held it back at about 170 fps, crashes on processors with many cores and between its threads, the hang when quitting, no Equip and Drop in the Pip-Boy for a controller that came later, uneven menu cursor, mouse acceleration, quiet radios and museum voices, clicks on another screen that sent the game to the background, room for 2048 open files instead of 512 (many plugins), title cards skipped (option). The voices are decoded by the current Vorbis library, music and radio by Windows' own MP3 decoder whatever codec packs are installed, and Intel graphics are shown to the game as a card it knows (made after the usual fix, not tested on Intel graphics).


240 fps
-------

Settings, Graphics: V-Sync off, and Frame Rate Limit at 240 or None.

Measured on a Radeon RX 9070 XT at 3840x2160 with every setting as it comes and Vulkan, the average of one full turn on the spot:

| Where | fps |
| --- | --- |
| 15 interiors, add-ons included | 284 to 507 |
| Megaton, Paradise Falls, two places in the D.C. ruins, Adams Air Force Base | 277 to 361 |
| 8 places in the open Wasteland | 200 to 306, three of them over 240 |
| Point Lookout | 202 |

Under 240 are water close by, which needs the world drawn twice, and the widest views. DirectX 9 made 207 to 382 in the six places it was measured in. Render Scale at 90% gave the slowest place a sixth more (measured with version 1.01).


Where the options are
-------

In the game: Settings, in the main menu or the pause menu.

| Page | Options |
| --- | --- |
| Graphics | Resolution, display mode, render scale, renderer, V-Sync, frame rate limit, anti-aliasing, MSAA transparency and water, TAA sharpness, TAA with SMAA, texture filter, frame rate counter, overall look |
| Detail | Distances for objects, characters, items, land, trees, grass and lights, grass density, bullet holes and blood, water |
| Shadows | Shadows, detail, edges, distance, count, self-shadows, tree shadows, ambient occlusion and its strength |
| Effects | Motion blur, depth of field, hit blur, drink and radiation blur, bloom, soft highlights, surface shine, eye adaptation, color tint, color grading, fog outdoors, fog indoors, heat haze, sun glare, sun rays, blood on screen, camera shake, lighting fixes |
| Picture | Sharpening, vignette, film grain, chromatic aberration, contrast, saturation, vibrance, gamma, warmth, dithering |
| Camera | Field of view, weapon view, idle camera, wide screen HUD, skip title cards, skip launcher, autosave copies, mouse acceleration |
| Controller | Button pictures, follow last used, look speeds, stick response, dead zones, inverted look, vibration, swap A and B, PlayStation and Switch pads |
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

- [DXVK](https://github.com/doitsujin/dxvk) (zlib licence), [Dear ImGui](https://github.com/ocornut/imgui) (MIT), [SDL 3](https://www.libsdl.org/) (zlib licence), [MinHook](https://github.com/TsudaKageyu/minhook) (BSD 2-clause), [libogg](https://github.com/xiph/ogg) and [libvorbis](https://github.com/xiph/vorbis) (BSD 3-clause), [zlib-ng](https://github.com/zlib-ng/zlib-ng) (zlib licence), [SMAA](https://github.com/iryoku/smaa) (MIT) and the sharpening of [FidelityFX CAS](https://github.com/GPUOpen-Effects/FidelityFX-CAS) (MIT), and the controller layouts of [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB) (zlib licence). Their licences are in `Fallout3Reborn/licenses`.

Fallout 3 GOTY Edition Reborn is released under the MIT licence. Fallout 3 is © Bethesda Softworks.
