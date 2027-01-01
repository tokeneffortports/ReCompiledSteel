<div align="center">

<img src="docs/images/banner.jpg" alt="ReCompiled Steel" width="100%">

# ReCompiled Steel

### Real Steel (Xbox 360, 2011) running natively on Windows, Linux / Steam Deck and Android through static recompilation, with a native Vulkan renderer, online multiplayer and robot mods.

[![Latest release](https://img.shields.io/github/v/release/tokeneffortports/ReCompiledSteel?style=for-the-badge&label=release&color=1c7f8a&labelColor=0a1014&cacheSeconds=300)](https://github.com/tokeneffortports/ReCompiledSteel/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/tokeneffortports/ReCompiledSteel/total?style=for-the-badge&color=1c7f8a&labelColor=0a1014&cacheSeconds=300)](https://github.com/tokeneffortports/ReCompiledSteel/releases)
![Platforms](https://img.shields.io/badge/platforms-Windows%20x64%20%7C%20Linux%20x86__64%20%7C%20Android%20arm64-46d7e1?style=for-the-badge&labelColor=0a1014)

<sub>The original Xbox 360 game code, statically recompiled to native code with the <a href="https://github.com/rexglue/rexglue-sdk">ReXGlue SDK</a>. <b>No game files included</b>: bring your own copy of Real Steel from your Xbox 360.</sub>

</div>

<img src="docs/images/hero.jpg" alt="A fight against Metro in the Underworld, rendered at 2560x1440" width="100%">

> [!IMPORTANT]
> **Wanted: someone to host a lobby server.** Online play needs a small server
> where players find each other, and there is no public one yet. It is one
> Python file and runs on a cheap VPS or a Raspberry Pi. It has never been
> tried over the real internet, so you would be the first.
> [How to help](#host-a-lobby-server)

## What you need

- **Windows** 10 or 11 (64-bit) with a Vulkan 1.3 graphics card, **or** 64-bit
  Linux / a Steam Deck, **or** an arm64 Android device with Vulkan 1.3, or 1.1 /
  1.2 with the extensions the game needs (tested on a Retroid Pocket Nova)
- **Your own copy of Real Steel** from an Xbox 360: the Xbox Live Arcade game
  and its title update (**required**), plus the add-on packs if you have them
  (all 22 are supported). The garage's Designer needs **REAL STEEL Add-on 01**;
  without it the game only offers its sample version

## Installing

1. Download **ReCompiledSteel-windows-x64-….zip** from the
   [latest release](https://github.com/tokeneffortports/ReCompiledSteel/releases/latest)
   and extract it anywhere you can write to.
2. Run **RealSteelSetup.exe**, point it at the folder with your Xbox 360 files
   and press **Install**. It finds the game, title update and add-ons by
   itself, puts the game in `game/` and `tu/` next to the program and the
   add-ons where the game keeps its saves.
3. Start **realsteel.exe**.

Saves are in `Documents\realsteel`. Every launch backs them up to `backups\`
next to them (the newest five are kept).

**Adding or checking add-ons later.** You don't have to install again: open
RealSteelSetup.exe and press **Check or add add-ons...** (on Linux, run
realsteel-setup). It shows a checklist of the game, its update and every add-on,
found or missing, repairs add-ons the game can't see, and adds more from a
folder. If something is missing in the game, copy that list into your report.

### Linux and Steam Deck

Download **ReCompiledSteel-linux-x64-….tar.gz** and extract it. On a Steam
Deck, do this in **Desktop Mode**. Run **realsteel-setup** (it uses the
desktop's file dialogs), then start **start.sh**. On the Deck, add `start.sh`
with **Games > Add a Non-Steam Game to My Library** and play it from **Game
Mode**. It holds 60 fps. Saves are in `~/.local/share/realsteel`.

### Android

1. Copy your Xbox 360 files (the game, its title update and any add-ons) to
   the device's storage or SD card.
2. Install **ReCompiledSteel-android-arm64-….apk** and open it.
3. Press **Allow file access**, then **Install game files**, and pick the
   folder you copied. The installer finds the game, title update and add-ons
   by itself and puts them in a `RealSteel` folder.
4. Press **Start**.

A built-in controller works as-is, and touch controls appear when no
controller is connected. The picture follows the way you hold the device, the
right way up either way round. More in [android/README.md](android/README.md).

**Graphics driver** (Qualcomm/Adreno devices): the game uses the device's own
driver. The launcher can load a custom Vulkan driver file you choose instead,
through [libadrenotools](https://github.com/bylaws/libadrenotools). It is off
unless you pick a file, entirely at your own risk, and not supported by this
project: check any problem with the system driver before reporting it.

### Windows SmartScreen

The release is not digitally signed, so Windows may warn the first time. If
you downloaded it from this repository's releases page, choose **More info**,
then **Run anyway**.

## Features

### Any resolution, any screen shape

The Xbox GPU is not emulated. The game still builds its Xbox 360 command
stream, and a renderer written for this game draws it directly with Vulkan,
using the game's own shaders translated ahead of time.

- Internal resolution from 720p up to 5K (2880p), MSAA, FXAA or both,
  anisotropic filtering up to 16x, v-sync on or off, HDR output on HDR
  displays
- **16:9, 16:10, 21:9 and 4:3**: the 3D view widens instead of stretching,
  and menus are laid out for the shape. The help bar sits at the bottom of
  the screen, and flashes and screen effects cover the whole picture.
- **Frame rate** 30, 60, 90 or 120, with the game at its normal speed in
  each. 90 and 120 are offered when the display refreshes that fast; online
  matches play at 60, like the original.
- 60 fps on a Steam Deck and on a Retroid Pocket Nova at its native 1280x960
- Older Android drivers that report Vulkan 1.1 or 1.2 can work too, through
  the extensions they offer; if something is missing the game says what

<img src="docs/images/ultrawide.jpg" alt="A fight at 21:9" width="98%">
<img src="docs/images/aspect-4-3.jpg" alt="The main menu at 4:3" width="32%"> <img src="docs/images/fight-4-3.jpg" alt="A fight at 4:3" width="32%"> <img src="docs/images/deck-16-10.jpg" alt="The main menu at 16:10, the Steam Deck's shape" width="32%">
<sub>21:9 ultrawide · 4:3 (the Retroid Pocket Nova's screen) · 16:10 (Steam Deck)</sub>

### Options for slower devices

Phones and older PCs that can't hold 60 fps get a set of options under
**Graphics**. Every one is **off by default**, so the game looks and plays
exactly as made unless you turn them on:

- **Internal resolution** down to 540p, 480p or 360p
- **Crowd** off: no audience in the stands (the biggest single saving in the
  arena)
- **Texture quality: Half**: large textures at half size, for less memory and
  faster loading
- **Keep game speed**: when the device can't draw 60 frames a second, the
  game keeps its normal speed and shows fewer frames, instead of running in
  slow motion
- **FXAA** in place of MSAA, and depth of field off

**Show frame rate** and **Show memory use** (game, free memory and GPU memory)
sit in any corner you choose, to see what each option buys you.

### Texture packs

**Enhancements > Export textures** saves every texture the game shows as a
PNG; **Enhancements > Texture pack** loads replacements for them, at any size,
from a `texture_pack` folder next to the game. Upscaled packs sharpen the
menus, logos, robot portraits and close-ups. On Windows,
[tools/make_texture_pack.ps1](tools/make_texture_pack.ps1) (also in the
Windows download) makes a pack from your exported textures with
[Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN), which you download
yourself; it leaves out normal maps and other textures that don't upscale
well. Use 2x for handhelds and 4x for a strong PC graphics card. Packs are
made from your own copy of the game, so none come with the project.

### Settings in the game's own menus

**HELP AND OPTIONS > GAME OPTIONS** has the game's own page first, then ours,
with tabs above the panel: Display, Graphics, Audio, Controls, Game,
Enhancements and Cheats. Change pages with LB / RB, or click or tap a tab. **F1** (or clicking
both sticks) opens the same settings as an overlay anywhere in the game.
**F11** toggles fullscreen and **F12** saves a screenshot.

<img src="docs/images/settings.jpg" alt="The settings pages inside the game's options panel" width="70%">

### Online multiplayer is back

Real Steel's online play ran on Xbox Live. Its own networking code is still in
the game, so this port gives it a network: **RANKED MATCH**, **PLAYER MATCH**,
**BATTLE RECORDS** and **LEADERBOARDS** work as they did in 2011. Matches are
found through a lobby server that anyone can host
([docs/lobby-server.md](docs/lobby-server.md)), on the local network, or by
typing an address. A match password keeps strangers out. Both players need
the same add-ons and mods; the panel next to the menu says what is missing.

<img src="docs/images/multiplayer.jpg" alt="The MULTIPLAYER menu with its connection panel" width="70%">

#### Host a lobby server

There is no public lobby server yet, so right now players have to run their
own or type in each other's addresses. If you have a machine that is always
on, you can change that:

- **What it is:** one Python file,
  [realsteel_lobby.py](tools/lobby/realsteel_lobby.py), with nothing else to
  install. It lists open matches, introduces players to each other and keeps
  the leaderboards. Fights go directly between the two players, so it needs
  very little power or bandwidth.
- **What you need:** Python 3.8 or newer and one open UDP port (28800).
- **How:** follow [the guide](docs/lobby-server.md). It covers Linux, Docker,
  Windows and a machine at home.
- **Then:** [open an issue](https://github.com/tokeneffortports/ReCompiledSteel/issues)
  with your server's address so other players can find it. The address will be
  public, so a VPS is a better choice than your home connection.

**This is untested in the real world.** We have only played matches through it
with copies of the game on our own machines, never between two homes over the
internet and never with a crowd. Expect problems, and please tell us what
works and what doesn't. Use the file from this page or from 0.8.3 or newer:
the one in older downloads copes worse with bad traffic.

### Fair fights between any two robots

In local multiplayer, **Y** on the robot select (or **Equalise robots** in the
Multiplayer settings) brings every robot to a battle rating of about 2500, all
within 500 of each other. Each one keeps its own balance of health, power,
attack, defence and speed, so a fast robot is still the fast one. It is off
until you turn it on, and saved robots are never changed.

### New tech moves

Three moves made for this project come with the game. Give them to a robot of
your own under **Customize > Profile > Tech Moves**:

- **BLACK FLASH** lands twice, and fills your stamina past full. Land it again
  within five seconds and it stacks, up to five times, faster and harder each
  time. Miss while you're stacking and you are left empty and stunned.
- **FIVE POINT CORE EXPLODER** is five strikes. If the first one lands, the other
  robot is stunned for the rest. If it doesn't, it costs you most of your
  stamina.
- **DODGE THIS** goes straight through a guard. It has to be dodged.

<p align="center">
<img src="docs/images/black-flash.jpg" alt="VESSEL landing BLACK FLASH on BLACK MAMBA" width="70%">
</p>

BLACK FLASH uses strong flashes; **Reduce flashes** in the Graphics settings
softens them. Making your own moves, in Blender or by changing one of the
game's: [docs/moves.md](docs/moves.md).

### Mods

A mod is a folder in `mods/`. Robots, arenas, tech moves and leagues all work
that way, and any of them can bring achievements. The **Mods** pages in the
game's options list what you have, switch each one on or off, say why one didn't
load, and remove it properly: saved robots wearing its parts get standard ones,
after a backup of your save. Every mod can have a fixed id, so everyone's copy
matches online; when two mods want the same one, the page moves one to a free
id.

| Make | Guide |
| --- | --- |
| Robots, and fighters for character select | [docs/modding.md](docs/modding.md) |
| Generators, hydraulic fluids and motherboards | [docs/modding.md](docs/modding.md#generators-fluids-and-motherboards) |
| Arenas | [docs/arenas.md](docs/arenas.md) |
| Tech moves | [docs/moves.md](docs/moves.md) |
| Leagues | [docs/leagues.md](docs/leagues.md) |
| Achievements | [docs/achievements.md](docs/achievements.md) |

### Robot mods

Drop a robot folder into `mods/` and its parts are in the garage. A mod can
have its own models, textures, name, stats and price, built on any of the 24
stock skeletons. The game builds each robot itself when it starts, from your
own copy of the game, so a mod is just its models and pictures: no game data,
nothing to run. It can also be a fighter of its own in character select, with
its own picture, fighting style, stats and moves. A single generator, fluid or
motherboard for any robot takes just a small text file. Mod robots and parts
need one of the game's later add-ons, **REAL STEEL Add-on 19 or newer**. If one
can't be loaded the game says which and why.

Four robots made for this project come with every release as a separate,
optional download (**ReCompiledSteel-mods-….zip**, public domain):

- **ANGLER**, a deep-sea salvage diving suit with an anglerfish lure
- **QUILLBACK**, a spiked speedster with seven glowing gems caged in its waist
- **BLACK MAMBA**, tall, black and gold, and quick to strike
- **VESSEL**, light and scrappy, and very hard to put down

The download also has the **NEW BLOOD LEAGUE**: all four in a row, VESSEL last,
under **Match Modes > Downloaded Stages**.

<img src="docs/images/new-blood.jpg" alt="VESSEL against BLACK MAMBA in local multiplayer" width="70%">

<img src="docs/images/new-robots.jpg" alt="ANGLER against QUILLBACK in local multiplayer" width="70%">

### New arenas

<p align="center">
<img src="docs/images/old-zoo.jpg" alt="Atom against Noisy Boy in THE OLD ZOO" width="70%">
</p>

**THE OLD ZOO** is a new place to fight in local multiplayer: an abandoned bear
pit on an autumn afternoon, with the crowd up on the rocks. Press **RB** on the
versus screen to change arena.

It is also the example for making your own. An arena is a folder with a model,
its pictures and a short text file; put it in `mods/` and the game does the
rest, up to nine at a time. The Blender scene is in
[arenas/old_zoo](arenas/old_zoo), and the guide is
[docs/arenas.md](docs/arenas.md). The career and online play are untouched.

### Fighters from Pacific Rim

If you also own Yuke's **Pacific Rim** (Xbox 360), **Import fighters** in the
setup program or the Android launcher brings its fighters into the game from
your own copy. Nothing from Pacific Rim comes with this project.

### And the rest

- **Achievements** with unlock pop-ups, and the full list in the game's menus
- **Keyboard controls** you can rebind, next to any controller the system
  knows
- **Touch controls** on Android that you can arrange: drag any button where
  you want it, and change its size, shape (circle, rounded, square or a
  curved kidney), angle, colour and see-through
- **Local multiplayer** on one PC with two controllers
- All 22 **add-on packs** (robots and stages), when you have them
- A **Cheats** tab (game speed, cash), English or Japanese, mute in the
  background, and **QUIT GAME** on the main menu (DOWNLOAD CONTENT is gone)

| Xbox button | Key | | Xbox button | Key |
| --- | --- | --- | --- | --- |
| Left stick | W A S D | | Right stick | arrow keys |
| A / B | Space / Backspace | | X / Y | J / K |
| LB / RB | U / I | | LT / RT | Shift / Ctrl |
| Start / Back | Enter / Tab | | D-pad (taunts) | 1 2 3 4 |

## Screenshots

<img src="docs/images/menu.jpg" alt="The main menu" width="49%"> <img src="docs/images/metro.jpg" alt="Metro entering the ring" width="49%">
<img src="docs/images/knockdown-4-3.jpg" alt="The knockdown minigame at 4:3" width="49%"> <img src="docs/images/fight-4-3.jpg" alt="A fight at 4:3" width="49%">

## Why a recompilation, and not Xenia?

Xenia is a great emulator, and it plays hundreds of games. This plays one,
and that is the point: the game's own code was translated once, ahead of time,
and compiled into a native program. Nothing is translated while you play,
nothing pretends to be the Xbox GPU, and there's no emulator around the game.
That's what makes the rest possible: any resolution and screen shape, 60 fps
on handhelds, online play on a network that outlived Xbox Live, mods loaded
from a folder, and settings in the game's own menus. If you want your whole
Xbox 360 library, use Xenia. If you want Real Steel to feel like it was made
for your PC, Steam Deck or handheld, this is for you.

## Known issues

- Online play has not been tested across the real internet yet, only between
  copies of the game on our own machines. It relies on the lobby server's hole
  punching, and a host may have to forward the UDP port the panel shows.
- On Android, the Retroid Pocket Nova is the main test device; a few phones
  have been tried too.

## Reporting problems

Open an [issue](https://github.com/tokeneffortports/ReCompiledSteel/issues)
with the newest `rex_latest.log` from next to the program, and say what you
were doing when it happened. On Android, press **Save diagnostics** in the
launcher and attach the zip it writes to `RealSteel/logs/`.

## Building it yourself

The recompiled C++ and the shader cache are generated from your own game
files, so the repository contains neither. In short: the ReXGlue SDK 0.10,
clang, CMake, Ninja and Python, your game files in `work/`, then
`cmake --preset win-amd64-release` and `cmake --build --preset
win-amd64-release` (`tools/build_linux.sh` on Linux, `android/` for Android).
Step by step: [docs/building.md](docs/building.md).

## Credits

- **Real Steel** (2011) by **Yuke's Co., Ltd.** for Xbox Live Arcade. Real
  Steel is a trademark and copyright of DreamWorks II Distribution Co., LLC.
  This is an unofficial fan project, not affiliated with or endorsed by
  Yuke's, DreamWorks or Microsoft, and it contains none of their files.
- **[ReXGlue SDK](https://github.com/rexglue/rexglue-sdk)** by tomcl7 and
  contributors: the static recompiler and the runtime the game runs on, which
  build on **[Xenia](https://github.com/xenia-project/xenia)**,
  **[XenonRecomp](https://github.com/hedge-dev/XenonRecomp)** and rexdex's
  recompiler work.
- **[XenosRecomp](https://github.com/hedge-dev/XenosRecomp)** by hedge-dev, the
  Xbox 360 shader translator (used with `thirdparty/XenosRecomp-realsteel.patch`),
  and **[Unleashed Recompiled](https://github.com/hedge-dev/UnleashedRecomp)**,
  which showed how a recompiled port should work.
- **[Skate 3 Android port](https://github.com/luisxl15/SKATE-3-ANDROID-PORT)** by
  luisxl15, whose notes on Android guided ours.
- Libraries, all downloaded by the build or part of the SDK (none are kept in
  this repository): [volk](https://github.com/zeux/volk), [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers),
  [zstd](https://github.com/facebook/zstd), [smol-v](https://github.com/aras-p/smol-v),
  [libadrenotools](https://github.com/bylaws/libadrenotools) (Android),
  and through the SDK [Dear ImGui](https://github.com/ocornut/imgui), [SDL3](https://github.com/libsdl-org/SDL),
  FFmpeg and more. Every one, with its
  licence, is in [packaging/licenses](packaging/licenses/THIRD-PARTY-LICENSES.txt).
- The Xbox 360 formats were understood thanks to Xenia, Free60 and the
  homebrew community. Real Steel's own formats (PAC archives, BPE compression,
  JBOY models) were worked out for this project.
- The engineering was done with **Claude** (Anthropic), through Claude Code.

[thefixinhixon's RealSteelRecomp](https://github.com/thefixinhixon/RealSteelRecomp)
is a separate ReXGlue recompilation of the same game; the two share no code.

## License

GPL-3.0 ([LICENSE](LICENSE)). The third-party pieces keep their own licences.
Nothing here grants any right to the game itself.
