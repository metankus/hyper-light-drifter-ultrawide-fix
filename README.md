# Hyper Light Drifter Ultrawide Fix

[![Download](https://img.shields.io/github/v/release/metankus/hyper-light-drifter-ultrawide-fix?label=download&style=flat-square)](https://github.com/metankus/hyper-light-drifter-ultrawide-fix/releases/latest) [![Downloads](https://img.shields.io/github/downloads/metankus/hyper-light-drifter-ultrawide-fix/total?style=flat-square)](https://github.com/metankus/hyper-light-drifter-ultrawide-fix/releases)

An **ultrawide / widescreen fix for Hyper Light Drifter** on PC. The game normally shows a 16:9 picture; with this mod it fills 21:9 screens (3440x1440, 2560x1080) and wider ones without stretching: you see more of the world on the left and right (Hor+), effects cover the full width, and the HUD can sit at the screen edges. Menus and pop-ups stay in the centered 16:9 area. It can also run the game at **120 FPS** at the normal game speed.

**[Download the latest version](https://github.com/metankus/hyper-light-drifter-ultrawide-fix/releases/latest)** (the `.zip` under Assets) and extract it into the game folder. Details below.

NOTE: version 1.2.0.2 is UNTESTED IN-GAME except for the fixes marked as
checked under CHANGES. The other changes since 1.2.0 were made from code
analysis only. If anything looks or feels wrong, use 1.2.0, the last fully
tested version, and please report it.

## What it does

- Gameplay: the camera is widened to your screen's aspect ratio (Hor+). You see
  more of the world on the left and right; pixels stay square. Rain, particles,
  lighting and screen effects cover the full width.
- Rooms narrower than your screen (shops, vaults, some boss arenas and
  challenge rooms) are shown at their full width with black bars on the sides,
  so you never look past the edge of a level. The gameplay HUD keeps its
  place on the screen there, on the black bars if needed.
- Gameplay HUD: by default halfway between the screen edges and its original
  position. Can be moved to the edges or kept in the original position - see
  CONFIGURATION.
- Menus (pause, settings, inventory, map), dialogue, tutorial pop-ups and
  confirmations stay in the centered 16:9 area, like in the original game.
  The menu follows the mouse correctly.
- The intro, title screen and autosave notice stay 16:9 with black bars,
  because their art is made for 16:9.
- 120 FPS (optional, on by default): with the game's own FPS option set to 60,
  the game runs at 120 frames per second at the normal game speed. Set
  Fps=60 in ultrawide.ini to keep the game's own 30/60 FPS.

The ultrawide part only does something when the game window is wider than
16:9. On a 16:9 or 16:10 screen the game looks exactly like the original (the
120 FPS option works on any screen).

## Installation

1. Open the game folder: in Steam, right-click Hyper Light Drifter >
   Manage > Browse local files.
   (Usually C:\Program Files (x86)\Steam\steamapps\common\HyperLightDrifter)
2. Copy version.dll and ultrawide.ini into that folder, next to
   HyperLightDrifter.exe.
3. Start the game and play in fullscreen. For 120 FPS, set the game's own
   FPS option to 60.

## Configuration (ultrawide.ini)

```
[Ultrawide]
Enabled=1        1 = mod on, 0 = mod off
Hud=between      between = halfway between the edges and the center (default)
                 edges   = HUD at the screen edges
                 center  = HUD in the centered 16:9 area (original position)
HudAspect=0      Width of the area the HUD spreads over with Hud=edges, as an
                 aspect ratio, e.g. 21:9, 2.0 or 16:10. 0 = the whole screen.
                 Useful on very wide screens to keep the HUD closer to the
                 center. Hud=between moves the HUD half of that distance.
```

```
[Framerate]
Fps=120          120 = 120 FPS while the game's FPS option is 60 (default)
                 60  = the game's own 30/60 FPS
```

```
[Debug]
Log=1            1 = write a short ultrawide_log.txt into the game folder
```

Hud and HudAspect can be changed while the game is running: save the file and
the HUD moves within about two seconds. Enabled, Fps and Log need a restart.
The ini file is optional; without it the values above are used. Comments in
the file must be on their own lines (starting with ;), not after a value.

## Known issues

- During the short screen-glitch effect, the extra area on the right is shown
  without the glitch's row shifts (its colour wash still applies).
- Co-op was not tested.
- Two rooms with a distant view (the cliff in the intro, the titan in the
  north): the background picture may end just inside the ultrawide view, as a
  small empty corner or a hard edge. Found in the game data, not checked
  in-game.

## Uninstall

Delete version.dll, ultrawide.ini and ultrawide_log.txt from the game folder.
The mod does not modify any game files or saves, so it can be added or removed
at any time.

## Compatibility

- Made for the Steam version of Hyper Light Drifter (Windows, Steam build
  10930509). Other versions (GOG, Epic, older builds) are untested.
- Tested at 3440x1440 in fullscreen. Other resolutions and aspect ratios use
  the same code but are untested.
- Do not combine it with another mod that also uses a version.dll file.
- Linux / Steam Deck (Proton), untested: Proton needs a DLL override. Set the
  game's launch options to:
   ```
   WINEDLLOVERRIDES="version=n,b" %command%
   ```
- If a game update changes the executable, the parts of the mod that patch the
  game's code directly switch themselves off safely and the log says
  "NOT hooked". Please report it.

## FAQ

**My antivirus complains about version.dll.**

The mod is a proxy DLL that the game loads instead of the Windows
version.dll. It forwards everything to the real one and changes the game's
rendering in memory. Heuristic scanners sometimes flag this technique. The full source code is in this repository.

**Something looks wrong.**

Please report it with a screenshot, your monitor resolution and the
ultrawide_log.txt file from the game folder.

**Does the game run faster at 120 FPS?**

No. The game's own 60 FPS mode already scales movement, animations and
timers by a factor per frame; the mod sets that factor for 120 frames per
second, so the game speed stays the same and only the motion is smoother.
If something feels off, set Fps=60 and please report it.

## How it works

version.dll is a proxy of the Windows system library. When the game starts it
redirects a few GameMaker built-in functions in memory: the camera and view
size, the application and screen surfaces, the GUI layer and some draw
functions. The GUI, made for a 480 pixel wide screen, is moved into the
centered 16:9 area draw by draw; the HUD gets its own offset. For 120 FPS it
sets the game speed to 120 and the game's per-frame time factors to match,
and adjusts the few places that assume 60 frames per second. The game files
on disk are never changed.

The source code can be built with Visual Studio 2022 (C++ x64 build tools) by
running build.bat; the result is build\version.dll.

## Changes

### 1.2.0.2

- Fixed (checked in the game): in the early cutscene with the giant dark robot
  a strip of the normal scenery stayed visible at the right side.
- Fixed (checked in the game): when the player died, the character jumped to
  the left just before the death animation.
- Changed: the pop-up next to the character can use the full width of the
  picture; it was held inside the middle 16:9 area.
- The tutorial pop-up that sat slightly left of the center in an earlier
  version is no longer off in the game.

### 1.2.0.1

- UNTESTED IN-GAME: made from code analysis only. See also KNOWN ISSUES.
- Changed: the gameplay HUD is meant to stay at the same place on the screen
  in every room. In rooms narrower than the screen it is drawn over the black
  bars instead of moving inwards with the picture.
- Changed: the HUD should no longer jump to its 16:9 position while the pause
  menu, inventory or map is open.
- Changed: the outfit menu and foreground scenery no longer get the sideways
  offset that is meant for the HUD.
- Changed: videos played in wide rooms are kept 16:9 in the middle.
- Changed at 120 FPS: counters that ran twice as fast as at 60 FPS now use the
  60 FPS speed: appearing, vanishing and drop platforms, time-slow fields,
  flame jets, turret lasers, mines, rocket acceleration, the jumps, dodge and
  attack timers of some enemies, tossed enemies, the shot buffer of two
  shotguns, the enemy white hit flash, door and elevator "locked" shakes, the
  scatter of collected bones, bullet trails and other small visual effects.

### 1.2.0

- New: 120 FPS mode ([Framerate] Fps=120 in ultrawide.ini, on by default;
  needs the game's FPS option set to 60).
- Fixed: enemy health bars were drawn far to the left of the enemy.
- Fixed: the red death screen covered only the left part of the screen.
- Fixed: the screen-glitch effect showed a coloured band on the right side.
- Fixed: the right screen edge flickered while walking left in wide rooms.
- Fixed: a thin dark strip at the left screen edge in wide rooms.

### 1.0.0

- First release.

## More mods

Other ultrawide fixes and mods: [metankus/Mods](https://github.com/metankus/Mods).
