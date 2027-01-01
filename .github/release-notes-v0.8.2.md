# ReCompiled Steel 0.8.2

Fixes from your reports, a fairer NEW BLOOD LEAGUE, and a new kind of mod.

## New

- **Mods can add generators, hydraulic fluids and motherboards.** One small
  text file makes a part that fits any robot in the garage. See
  [docs/modding.md](https://github.com/tokeneffortports/ReCompiledSteel/blob/main/docs/modding.md#generators-fluids-and-motherboards).
- **Mod robots can have up to four paint areas per part** in the garage's
  Designer. Before, it listed areas that did nothing.
- **Mod moves can set the damage to the part they hit** (`part_damage`).

## Changed

- **BLACK FLASH** hits a little harder and does heavy damage to the part it
  strikes.
- **NEW BLOOD LEAGUE:** ANGLER could hardly be hurt. Boosted league opponents now
  get quicker instead of only tougher. Their ratings are the same, and VESSEL is
  still the hardest.

## Fixed

- **Thin lines in the menus** and on the title and loading screens at
  resolutions above 720p.
- **Spectators popping in and out** at the edges of the picture on screens that
  aren't 16:9. THE OLD ZOO showed it most.
- The **POWER CHARGE bar** ran past its end after a BLACK FLASH.

Designer itself is a paid extra of the original game: it needs **REAL STEEL
Add-on 01**, and without it you get the game's sample version.

## Downloads

| File | For |
| --- | --- |
| `ReCompiledSteel-windows-x64-0.8.2.zip` | Windows 10 / 11, 64-bit: run RealSteelSetup.exe, then realsteel.exe |
| `ReCompiledSteel-linux-x64-0.8.2.tar.gz` | Linux and Steam Deck: run realsteel-setup, then start.sh |
| `ReCompiledSteel-android-arm64-0.8.2.apk` | Android, arm64: install, then **Install game files** in the app |
| `ReCompiledSteel-mods-0.8.0.zip` | Optional: four robots and their league (public domain, CC0). The same file as in 0.8.0. Needs Add-on 19 or newer |

To update, copy the new files over the old ones. Your saves and settings stay.
To play online, both of you need 0.8.2 and the same mods.

You need your own copy of Real Steel from an Xbox 360: the game and its
title update, plus the add-ons if you have them. Third-party licences are in the `licenses`
folder of each download.

## Checksums (SHA-256)

```
15871a12141d3ee76d76d662e7e5de749dcd668f9208649cb557ef73beb0cd1f  ReCompiledSteel-windows-x64-0.8.2.zip
e97f0cb06c0ccdbe2c2be1805ae89df1e5855b6b831bfc52eb99ecabe5c6e849  ReCompiledSteel-linux-x64-0.8.2.tar.gz
fc34b38f05eaeed526094936b9fade69cf20e2b67ebd55c418ea257e08d72ce7  ReCompiledSteel-android-arm64-0.8.2.apk
3ca7d8b341bdf99e77aa1755df8b195aca8f6cf7b314015697a76c03c5c6aff7  ReCompiledSteel-mods-0.8.0.zip
```

Only download from this page, and compare the checksum if a copy reached you
some other way (`certutil -hashfile <file> SHA256` on Windows, `sha256sum
<file>` on Linux).
