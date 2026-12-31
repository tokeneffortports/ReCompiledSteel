# ReCompiled Steel 0.8.0

Three new tech moves, two new robots, a new league, and mods you can manage
inside the game. (There was no 0.7: its moves are in here.)

## New

- **Three tech moves** made for this project. Give them to a robot of your own
  under **Customize > Profile > Tech Moves**:
  - **BLACK FLASH** lands twice and fills your stamina past full. Land it again
    within five seconds and it stacks, up to five times. Miss while you're
    stacking and you are left empty and stunned.
  - **FIVE POINT CORE EXPLODER** is five strikes. If the first one lands, the
    other robot is stunned for the rest. If it doesn't, it costs you most of
    your stamina.
  - **DODGE THIS** can't be blocked. It has to be dodged.
- **Reduce flashes**, in the Graphics settings, softens the strong flashes of
  BLACK FLASH.
- **BLACK MAMBA and VESSEL** join ANGLER and QUILLBACK in the optional robots
  download, and all four are now in character select.
- **NEW BLOOD LEAGUE**, in the same download: all four in a row, VESSEL last,
  under **Match Modes > Downloaded Stages**.
- **Mods pages in the game's options.** See what you have, switch each mod on or
  off, find out why one didn't load, and remove one properly. Saved robots
  wearing its parts get standard ones, after a backup of your save.

## For mod makers

- **Tech moves**, made in Blender or by changing one of the game's: `MOVES.md`
- **Fighters for character select**, with their own picture, fighting style,
  stats and moves. There is room for 80: `MODDING.md`
- **Leagues**: `LEAGUES.md`
- **Achievements** for any mod: `ACHIEVEMENTS.md`
- **Fixed ids** for every kind of mod, so everyone's copy matches online. When
  two mods want the same one, the Mods page moves one to a free id.

## Fixed

- **Setup missed add-ons in subfolders.** It only looked in the folder you
  picked, so it could install none of them. It now finds them all.
- **Mod robots and add-ons.** Mod robots need **REAL STEEL Add-on 19 or newer**.
  With only older add-ons installed, the game said you had none. The game, the
  setup program and the Android launcher now tell you what is missing.
- **No sound after coming back.** Quitting while the game was muted in the
  background could leave the sound off for good.

## Downloads

| File | For |
| --- | --- |
| `ReCompiledSteel-windows-x64-0.8.0.zip` | Windows 10 / 11, 64-bit: run RealSteelSetup.exe, then realsteel.exe |
| `ReCompiledSteel-linux-x64-0.8.0.tar.gz` | Linux and Steam Deck: run realsteel-setup, then start.sh |
| `ReCompiledSteel-android-arm64-0.8.0.apk` | Android, arm64: install, then **Install game files** in the app |
| `ReCompiledSteel-mods-0.8.0.zip` | Optional: four robots and their league (public domain, CC0). Needs Add-on 19 or newer |

To update, copy the new files over the old ones. Your saves and settings stay.
If you use the robots, get the new mods download too. To play online, both
players need this version and the same mods.

You need your own copy of Real Steel from an Xbox 360: the game and its
title update, plus the add-ons if you have them. Third-party licences are in the `licenses`
folder of each download.

## Checksums (SHA-256)

```
1e7392a730b79059cc458cc2cbd575d91afcd8677f9af1c2358de1119f006413  ReCompiledSteel-windows-x64-0.8.0.zip
c70c4dbfcaaf9b185ec1561eaa8a845ebae6a28e8fc1d2cdce82a536f2981874  ReCompiledSteel-linux-x64-0.8.0.tar.gz
fb9563963f36c17c802c2376dba18a74302135c53e2934f0c296eeb6fa1e7731  ReCompiledSteel-android-arm64-0.8.0.apk
3ca7d8b341bdf99e77aa1755df8b195aca8f6cf7b314015697a76c03c5c6aff7  ReCompiledSteel-mods-0.8.0.zip
```

Only download from this page, and compare the checksum if a copy reached you
some other way (`certutil -hashfile <file> SHA256` on Windows, `sha256sum
<file>` on Linux).
