# Fallout 3 GOTY Edition Reborn

Fallout 3 (GOG, Game of the Year Edition, 1.7.0.3) on modern PCs: Vulkan through DXVK, 4K, 8K and ultrawide, 30 to 240 fps and more at the right game speed, a FOV slider up to 120, render scale, a new TAA, Temporal SMAA and SMAA, ambient occlusion, sharper and further shadows, longer draw distances, seven new pages inside the game's own Settings menu, support for almost every controller with button prompts to match, copies of the autosave, and fixes for its crashes and its stutter.

> [!WARNING]
> Claude was used to do a lot of this work.
>
> I just provide files and give it the vision.

The mod is `d3d9.dll`, which sits next to the game, plus the `Fallout3Reborn` folder (DXVK for Vulkan, the controller layouts, the button pictures and the readme). None of the game's files is changed.


Installation
-------

1. Download the zip from the latest release on the [Releases](../../releases).
2. Copy `d3d9.dll` and the `Fallout3Reborn` folder to the game directory next to `Fallout3.exe`.
3. Start `Fallout3.exe`.

To uninstall, delete `d3d9.dll` and the `Fallout3Reborn` folder.


Features
-------

- **Vulkan (DXVK):** on by default, with a switch back to DirectX 9, which is also used on its own when there is no Vulkan 1.3 driver.
- **Resolution and view:** any resolution, ultrawide and super ultrawide without stretching, the HUD at the screen's edges or in the middle. Fullscreen, borderless window or windowed, render scale from 50 to 200%.
- **Frame rate:** the engine is given the real frame time and makes one physics step per frame. Walking is as fast at 230 fps as at 60, jumps are the same height within 8% from 30 to 450 fps. See [240 fps](#240-fps).
- **Anti-aliasing:** TAA (the default), Temporal SMAA, SMAA (Low to Ultra) or FXAA, drawn before the HUD. TAA follows the camera, people, moving objects and the weapon, and has a sharpness setting.
- **Shadows:** up to 4096, smoother edges, further and for more people. On Radeon cards they get the 32-bit shadow map the engine gave to GeForce cards only.
- **Ambient occlusion**, new to this game, and sun rays (off as it comes).
- **Draw distances** beyond Ultra for objects, people, items, land, trees, grass and lights, denser grass, more bullet holes and blood, better water reflections, 16x texture filtering.
- **One switch each:** motion blur, depth of field, hit blur, bloom, eye adaptation, color grading, fog, heat haze, sun glare, sun rays, blood on the screen, camera shake, ambient occlusion, vignette, film grain, chromatic aberration, dithering and the idle camera, plus sharpening, contrast, saturation, vibrance, gamma and warmth.
- **Bright ground and shiny textures:** Soft Highlights brings back the detail where sunlit ground turns white (the HDR light goes far over what a screen can show), and Surface Shine turns down or off the bright specular glow on objects. Both keep the game's own look until they are changed.
- **Overall look:** one switch between the game's original look and the mod's improved one.
- **Controllers:** Xbox, DualShock 4, DualSense, Switch Pro and most others, with their own button pictures in the game's style. The prompts follow what was used last, controller or keyboard. Every action can have another button (Controls, Action Mapping).
- **Copies of the autosave:** the two before the current one are kept and are in the game's own Load list.
- **Fixes:** stutter from the engine's clock, timers that held it back at about 170 fps, crashes on processors with many cores and between its threads, the hang when quitting, no Equip and Drop in the Pip-Boy for a controller that came later, uneven menu cursor, mouse acceleration, quiet radios, the launcher no longer needed for graphics, title cards skipped (option).


240 fps
-------

Settings, Graphics: V-Sync off, and Frame Rate Limit at 240 or None.

Measured on a Radeon RX 9070 XT at 3840x2160 with every setting as it comes and Vulkan, the average of one full turn on the spot:

| Where | fps |
| --- | --- |
| 15 interiors, add-ons included | 288 to 476 |
| Megaton, Paradise Falls, two places in the D.C. ruins, Adams Air Force Base | 282 to 368 |
| 8 places in the open Wasteland | 212 to 333, five of them over 240 |
| Point Lookout | 220 |

Under 240 are water close by, which needs the world drawn twice, and the widest views. With Render Scale at 90% the slowest of these places made 248. DirectX 9 made 230 to 327 in the five places it was measured in.


Where the options are
-------

In the game: Settings, in the main menu or the pause menu.

| Page | Options |
| --- | --- |
| Graphics | Resolution, display mode, render scale, renderer, V-Sync, frame rate limit, anti-aliasing, TAA sharpness, TAA with SMAA, texture filter, frame rate counter, overall look |
| Detail | Distances for objects, characters, items, land, trees, grass and lights, grass density, bullet holes and blood, water |
| Shadows | Shadows, detail, edges, distance, count, self-shadows, tree shadows, ambient occlusion and its strength |
| Effects | Motion blur, depth of field, hit blur, bloom, soft highlights, surface shine, eye adaptation, color grading, fog, heat haze, sun glare, sun rays, blood on screen, camera shake |
| Picture | Sharpening, vignette, film grain, chromatic aberration, contrast, saturation, vibrance, gamma, warmth, dithering |
| Camera | Field of view, weapon view, idle camera, wide screen HUD, skip title cards, autosave copies, mouse acceleration |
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

- [DXVK](https://github.com/doitsujin/dxvk) (zlib licence), [Dear ImGui](https://github.com/ocornut/imgui) (MIT), [SDL 3](https://www.libsdl.org/) (zlib licence), [MinHook](https://github.com/TsudaKageyu/minhook) (BSD 2-clause), [SMAA](https://github.com/iryoku/smaa) (MIT) and the sharpening of [FidelityFX CAS](https://github.com/GPUOpen-Effects/FidelityFX-CAS) (MIT), and the controller layouts of [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB) (zlib licence). Their licences are in `Fallout3Reborn/licenses`.

Fallout 3 GOTY Edition Reborn is released under the MIT licence. Fallout 3 is © Bethesda Softworks.
