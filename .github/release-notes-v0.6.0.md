# ReCompiled Steel 0.6.0

A new arena, support for making your own, and an option that makes any two
robots a fair match.

## New

- **THE OLD ZOO.** A new place to fight in local multiplayer: an abandoned bear
  pit on an autumn afternoon, with the crowd up on the rocks. Press **RB** on
  the versus screen to change arena.
- **Arena mods.** An arena is a folder with a model, its pictures and a short
  text file. Put it in `mods` and the game does the rest: no tools for players,
  up to nine arenas at a time. The Old Zoo is the worked example, with its
  Blender scene in the repository, and the guide is `ARENAS.md` in the download.
- **Equalise.** Press **Y** on the robot select in local multiplayer and every
  robot gets a battle rating of about 2500, all within 500 of each other. Each
  keeps its own balance of health, power, attack, defense and speed. It is off
  until you turn it on, and it is in the settings too, under Multiplayer.

Mod arenas are only offered in local multiplayer. The career, online matches and
your saves never use them, so you can add and delete them at any time.

## Fixed

- **Mod folders with names in other alphabets.** On a PC set to another
  language, one such folder kept every mod robot from loading.
- **See-through pictures hiding what is behind them.** The clear parts of nets
  and similar pictures could blot out things further away.

## Downloads

| File | For |
| --- | --- |
| `ReCompiledSteel-windows-x64-0.6.0.zip` | Windows 10 / 11, 64-bit: run RealSteelSetup.exe, then realsteel.exe |
| `ReCompiledSteel-linux-x64-0.6.0.tar.gz` | Linux and Steam Deck: run realsteel-setup, then start.sh |
| `ReCompiledSteel-android-arm64-0.6.0.apk` | Android, arm64: install, then **Install game files** in the app |
| `ReCompiledSteel-mods-0.6.0.zip` | Optional: the ANGLER and QUILLBACK robots (public domain, CC0) |

To update, copy the new files over the old ones. Your saves and settings stay.

You need your own copy of Real Steel from an Xbox 360: the game and its
title update, plus the add-ons if you have them. Third-party licences are in the `licenses`
folder of each download.

## Checksums (SHA-256)

```
8bae2dcafb7c1dea1af4cc0a524df626d31ca2fc082da4b32bc81cb07edfcf0a  ReCompiledSteel-windows-x64-0.6.0.zip
b92da16aa7ddd87a159c2cc9a4352461b797fe56215a8756b088281a78b60f12  ReCompiledSteel-linux-x64-0.6.0.tar.gz
6f92d31076d329059dd11d7d73da3d5121e1514daa5d92c5a2cc14e03c9ba528  ReCompiledSteel-android-arm64-0.6.0.apk
3691e2e317222fdfee54dadf2b0bbb10342fcdba052f466a9203ac355e1ee58f  ReCompiledSteel-mods-0.6.0.zip
```

Only download from this page, and compare the checksum if a copy reached you
some other way (`certutil -hashfile <file> SHA256` on Windows, `sha256sum
<file>` on Linux).
