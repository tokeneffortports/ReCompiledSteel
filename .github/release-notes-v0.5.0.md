# ReCompiled Steel 0.5.0

The remaining add-on packs now work, and several problems reported on the
issues page are fixed.

## New

- **All 22 add-on packs work together.** Packs 23 to 26 used to stop mod robots
  and imported fighters from loading. Everything now works side by side.
- **The setup program accepts add-ons that are already unpacked**, as folders,
  as well as the original package files.
- **A warning when the game can't save.** If something blocks the save folder,
  the game now says so at the start instead of losing your progress. On Windows
  the usual cause is Controlled folder access in Windows Security: allow
  realsteel.exe there.

## Fixed

- **Glow in the wrong place.** The glow around bright lights could sit away from
  the light it belongs to.
- **Mod robots' part names.** With the newer add-ons installed, their parts
  showed the name of the robot they are based on.
- **Spectators at the edge of the picture.** The game now draws a little past
  the edges, so that people in the crowd should no longer vanish while part of
  them still shows.

## Changed

- **Fighters imported from Pacific Rim are much stronger in their league
  stages**, with ratings around 10,000 to 14,000. In multiplayer they stay level
  with the game's own top robots.

**If you have already imported the Pacific Rim fighters, import them again** to
get the new league strength: use **Import fighters** in the setup program or the
Android launcher, as you did the first time.

**Before you add packs 23 to 26:** the game ties a save to the add-ons it was
made with. Once you have saved with the new packs installed, that save will not
load if you remove them.

## Downloads

| File | For |
| --- | --- |
| `ReCompiledSteel-windows-x64-0.5.0.zip` | Windows 10 / 11, 64-bit: run RealSteelSetup.exe, then realsteel.exe |
| `ReCompiledSteel-linux-x64-0.5.0.tar.gz` | Linux and Steam Deck: run realsteel-setup, then start.sh |
| `ReCompiledSteel-android-arm64-0.5.0.apk` | Android, arm64: install, then **Install game files** in the app |
| `ReCompiledSteel-mods-0.5.0.zip` | Optional: the ANGLER and QUILLBACK robots (public domain, CC0) |

You need your own copy of Real Steel from an Xbox 360: the game and its
title update, plus the add-ons if you have them. Third-party licences are in the `licenses`
folder of each download.

## Checksums (SHA-256)

```
a22f3f5497796ab9d181a63cf1f96ea4807db325e4362b9d199d0e7475a4570f  ReCompiledSteel-windows-x64-0.5.0.zip
0c4173575407ef6ae404e0a960c917e0aefae01025208c98ca2cb1c095367d00  ReCompiledSteel-linux-x64-0.5.0.tar.gz
4d6ce30c0b83ba9f605284481b2bf4821aef7a847d1dd8deee0b3dd1c30e7a14  ReCompiledSteel-android-arm64-0.5.0.apk
389282f8bf67e2522a103495581ae4e70bd2443e7e22d02770c17595269a2732  ReCompiledSteel-mods-0.5.0.zip
```

Only download from this page, and compare the checksum if a copy reached you
some other way (`certutil -hashfile <file> SHA256` on Windows, `sha256sum
<file>` on Linux).
