# ReCompiled Steel 0.8.1

A small update that fixes how the robots look.

## Fixed

- **Harsh white edges on robots.** Reflections were pointing the wrong way, so
  the edges of shiny robots burned out to white. Noisy Boy on the select screen
  showed it most, and now matches the console. Every earlier version has this.
  Thanks for reporting it.

New since 0.6.0? See the [0.8.0 notes](https://github.com/tokeneffortports/ReCompiledSteel/releases/tag/v0.8.0)
for the tech moves, robots, league and mods pages.

## Downloads

| File | For |
| --- | --- |
| `ReCompiledSteel-windows-x64-0.8.1.zip` | Windows 10 / 11, 64-bit: run RealSteelSetup.exe, then realsteel.exe |
| `ReCompiledSteel-linux-x64-0.8.1.tar.gz` | Linux and Steam Deck: run realsteel-setup, then start.sh |
| `ReCompiledSteel-android-arm64-0.8.1.apk` | Android, arm64: install, then **Install game files** in the app |
| `ReCompiledSteel-mods-0.8.0.zip` | Optional: four robots and their league (public domain, CC0). The same file as in 0.8.0. Needs Add-on 19 or newer |

To update, copy the new files over the old ones. Your saves and settings stay.
You can play online with someone on 0.8.0, as long as you both have the same
mods.

You need your own copy of Real Steel from an Xbox 360: the game and its
title update, plus the add-ons if you have them. Third-party licences are in the `licenses`
folder of each download.

## Checksums (SHA-256)

```
56d81cbded4111c09e004d90087d307d31f2c9f1994f5a398f13b4f39c31b694  ReCompiledSteel-windows-x64-0.8.1.zip
8222a1500209ae1aed30a35d4a74484ea856443b679fa2272bb89b2c7f222a0e  ReCompiledSteel-linux-x64-0.8.1.tar.gz
0fae025a4b8c0bb634346b62c2ab3aa73d0fd2bf4656435e1a66754cded7190e  ReCompiledSteel-android-arm64-0.8.1.apk
3ca7d8b341bdf99e77aa1755df8b195aca8f6cf7b314015697a76c03c5c6aff7  ReCompiledSteel-mods-0.8.0.zip
```

Only download from this page, and compare the checksum if a copy reached you
some other way (`certutil -hashfile <file> SHA256` on Windows, `sha256sum
<file>` on Linux).
