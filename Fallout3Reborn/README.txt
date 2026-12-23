Fallout 3 GOTY Edition Reborn 1.02
==================================

Modern PC fixes and options for Fallout 3 (GOG, Game of the Year Edition,
version 1.7.0.3).

All settings are in the game, in its own Settings menu: Graphics, Detail,
Shadows, Effects, Picture, Camera and Controller are new pages next to
Gameplay, Display, Audio and Controls. They work with a controller, the
keyboard and the mouse.


INSTALL
-------
1. Copy d3d9.dll and the Fallout3Reborn folder next to Fallout3.exe.
2. Start Fallout3.exe. The launcher is not needed for graphics any more (it is
   still where add-ons are switched on: Data Files).

None of the game's files is changed. The mod gives the engine its settings in
memory; Fallout.ini and FalloutPrefs.ini keep your own values. The mod's
settings are in Fallout3Reborn\Fallout3Reborn.ini.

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
  - Fullscreen, borderless window or windowed; render scale 50 to 200%
  - A resolution of another shape than the screen's is shown in its own shape
  - After "Restart now" the game comes back to the front

Frame rate
  - The engine is given the real frame time, a fraction of a millisecond
    exact. It counted whole milliseconds from a clock with 15.6 ms steps (the
    game's well-known stutter) and slept to stay under 100 FPS
  - Its other timers slept until 10 ms had gone by, every frame. That held
    the game back at about 170 FPS on the PC this was made on. They get the
    real time too
  - Physics makes one step per frame of the frame's own length. Measured:
    walking is as fast at 230 FPS as at 60, jumps are the same height within
    8% from 30 to 450 FPS
  - Water you can not see costs nothing any more: the engine drew the world a
    second time for its reflections and copied the picture for it, every frame
  - Limit: the screen's rate, 30 to 360, or none
  - For 240 FPS: V-Sync off, and Frame Rate Limit at 240 or None. Measured on
    a Radeon RX 9070 XT at 3840x2160, every setting as it comes, Vulkan, the
    average of one full turn on the spot:
      15 interiors, add-ons included              288 to 476
      Megaton, Paradise Falls, two places in the
        D.C. ruins, Adams Air Force Base          282 to 368
      8 places in the open Wasteland              212 to 333 (5 over 240)
      Point Lookout                               220
    With Render Scale at 90% the slowest of these places made 248.
    DirectX 9 made 230 to 327 in the five places it was measured in

Picture
  - Anti-aliasing before the HUD: TAA (the default; it follows the camera,
    people, moving objects and the weapon), Temporal SMAA, SMAA Low to Ultra,
    FXAA. TAA has a sharpness setting
  - 16x texture filtering
  - Further objects, people, items, land, trees, grass and lights than the
    game's Ultra; denser grass; more bullet holes and blood; water reflections
    of 2048 with everything in them
  - Shadows of up to 4096 with smoother edges, further, and for more people.
    On Radeon cards the engine kept the shadow map's distances in 8 bits:
    shadows came off what casts them and spots lay on lit walls. They get the
    32-bit kind now
  - Ambient occlusion (new to this game)
  - Overall Look: one switch between the game's original look and the mod's

One switch each
  - Motion blur, depth of field, hit blur, bloom, eye adaptation, color
    grading, fog, heat haze, sun glare, sun rays, blood on the screen, camera
    shake, ambient occlusion, vignette, film grain, chromatic aberration,
    dithering, idle camera
  - Soft Highlights (Effects page, Off to 100%): sunlit ground turned white
    where the HDR light goes far over what a screen can show; this holds it
    back and the detail returns. Off is the game's own picture
  - Surface Shine (Effects page, 100% to Off): the bright specular glow on
    metal, stone and other objects
  - Heat haze off leaves stealth fields as they are, so nobody turns
    invisible with it
  - Sun rays are the mod's own and off as it comes: the engine has a pass for
    them that Bethesda left unfinished
  - Sharpening, contrast, saturation, vibrance, gamma, warmth
  - Field of view 65 to 120, and one for the hands and weapon

Controllers
  - Xbox, DualShock 4, DualSense, Switch Pro and most others (SDL 3)
  - Button pictures to match in the game's own style, everywhere it shows any
  - The prompts and menus follow what was used last, controller or keyboard,
    without the "controller has been disconnected" box
  - Every action can have another button: Controls, Action Mapping. The
    pictures follow
  - Look speed for each axis, stick response, dead zones, inverted camera,
    vibration strength, A and B swapped
  - Fixed: the Pip-Boy's Items page had no Equip and Drop for a controller
    that came after the game was loaded

Fixes
  - Crashes: the engine's queue for work of its other threads could run over;
    the interface's lists were changed by two threads at once; resetting the
    controls after changing between controller and keyboard; the settings the
    engine needs on processors with many cores
  - Quitting ends the game at once instead of hanging
  - The title cards at the start are skipped (option)
  - Copies of the autosave: the two before the current one are kept as
    autosave-previous1 and autosave-previous2, in the game's own Load list
  - No mouse acceleration; the menus' cursor is as fast up and down as to the
    sides
  - Radios and other muffled sounds are not made quieter on top (Audio page,
    Full Radio Volume)


NOT IN THIS GAME
----------------
  - Fallout 3 has no screen-space reflections, lens dirt, chromatic aberration
    or vignette of its own (the last two are the mod's)
  - The glow of the HUD is painted into its pictures and letters: there is
    nothing to switch off
  - Its camera does not turn back behind the player by itself, and it has no
    filmed cutscenes: conversations use their own zoom, which the field of
    view setting leaves alone


KNOWN LIMITS
------------
  - Lakes and rivers close by and the widest views of the Wasteland are the
    slowest places: 212 to 240 FPS at 4K on the PC it was made on
  - The menu's background picture stays 16:9 on wider screens
  - Settings that are used after a restart say so when you leave the page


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
The mod is released under the MIT licence. It contains DXVK (zlib licence),
SDL 3 (zlib), MinHook (BSD 2-clause), Dear ImGui (MIT), SMAA (MIT), the
sharpening of FidelityFX CAS (MIT) and the controller layouts of
SDL_GameControllerDB (zlib). Their licences are in the licenses folder.

Fallout 3 is (c) Bethesda Softworks.
