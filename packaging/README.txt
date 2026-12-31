RECOMPILED STEEL
================
Real Steel, recompiled: a native PC port of the Xbox 360 game.

This is Real Steel (Xbox 360, 2011) recompiled to run natively on your
computer. It contains no game data: you need your own copy of the game.

SETUP
-----
1. Copy your Real Steel files from the Xbox 360 to this PC: the game, its
   title update (required) and the add-on packs (optional). The setup finds
   the right files in whatever folder you copied them to.
2. Windows: run RealSteelSetup.exe in this folder.
   Linux / Steam Deck: run realsteel-setup (in Desktop Mode on the Deck).
   Point it at the folder you copied and press Install.
3. Windows: start realsteel.exe.   Linux: start.sh
   Steam Deck: add start.sh to Steam as a non-Steam game and launch it from
   Gaming Mode.

The game opens windowed at 1280x720 (F11 switches to fullscreen). Settings
are in the game's own menus: HELP AND OPTIONS > GAME OPTIONS, then LB / RB
(or the tabs above the panel) for display, graphics, audio, controls and
online play. F1 (or clicking both sticks) opens the same settings as an
overlay anywhere in the game.
Saves are in Documents\realsteel (Windows) or ~/.local/share/realsteel
(Linux). Settings are saved in realsteel_settings.cfg beside the game.

CONTROLS (keyboard defaults, change them on the settings page)
--------
  Move: W A S D      Punches: J K      Guard / dodge: Shift, Ctrl
  Special / taunt: U I      Camera: arrow keys      Confirm: Space
  Back: Backspace    Menu: Enter    Settings: F1    Quit: main menu > QUIT GAME

MULTIPLAYER
-----------
The MULTIPLAYER menu finds other players through a lobby server: enter its
address on the panel next to the menu (or Settings > Game > Lobby server).
Whoever runs the server you play on gives you the address; to run one for
your friends, see LOBBY_SERVER.md and tools/lobby/realsteel_lobby.py (one
Python file). Without a server, matches are found on the local network, or
by typing the host's public address (the host forwards the UDP port shown).
Both players need the same add-ons and mods; the panel next to the MULTIPLAYER
menu says which mods are missing when a match is hidden.

EXTRAS
------
F12 saves a screenshot to the screenshots folder. Every launch copies your
saves to backups\ next to them (newest five kept). The settings page has a
Cheats tab (game speed, cash) and a Language choice (English / Japanese).

MODS
----
Drop a mod's folder into mods/ and start the game. There are robots
(MODDING.md), arenas (ARENAS.md), tech moves (MOVES.md) and leagues
(LEAGUES.md), and any of them can bring achievements (ACHIEVEMENTS.md).
Robots need one of the game's later add-ons, REAL STEEL Add-on 19 or newer.

To switch a mod off or remove it: HELP AND OPTIONS > GAME OPTIONS, then LB to
the Mods pages. Removing one there also tidies up saved robots that use it.

THE OLD ZOO, an arena for local multiplayer, comes with the game: press RB on
the versus screen. So do three tech moves, BLACK FLASH, FIVE POINT CORE
EXPLODER and DODGE THIS: Assembly Mode > your robot > Customize > Profile >
Tech Moves. BLACK FLASH flashes: Settings > Graphics > Reduce flashes makes
the effects of added moves softer.

Y on the robot select turns Equalise on: every robot gets about the same
battle rating.

FIGHTERS FROM PACIFIC RIM
-------------------------
If you also own Yuke's Pacific Rim (Xbox 360), the setup's Import fighters
button brings its fighters into the game from your own copy.

FRAME RATE AND TEXTURE PACKS
----------------------------
Settings > Display > Frame rate: 30, 60, 90 or 120 (the game keeps its
normal speed; 90 / 120 need a display that fast; online matches play at 60).
Settings > Enhancements > Export textures writes the game's textures to
texture_export\; upscale them (Windows: make_texture_pack.ps1 with
Real-ESRGAN, see the comments at its top) into texture_pack\ and switch on
Enhancements > Texture pack.

FIRST RUN ON WINDOWS
--------------------
Windows shows "Windows protected your PC" for an unsigned download like this
one: click "More info", then "Run anyway". The Visual C++ runtime files the
game needs are in this folder, nothing else has to be installed.

PROBLEMS
--------
rex_latest.log and rs_native_print.log beside the game say what happened.
Source code, updates, issues and credits:
https://github.com/tokeneffortports/ReCompiledSteel
ReCompiled Steel is free software under the GPL-3.0 (LICENSE); the
licences of the components it is built on are in the licenses folder. The
game itself stays Yuke's and DreamWorks'.
