# ReCompiled Steel 0.8.3

A small release, mainly for AMD graphics cards.

## Fixed (we think): garbled graphics on AMD cards

Some players with AMD cards get blocky noise all over the picture after the
title screen. We found mistakes in how the game prepares its textures and
pictures that other cards put up with, and that are the likely cause.

**We don't have an AMD card, so we can't confirm it.** If you have one, please
tell us in [#13](https://github.com/tokeneffortports/ReCompiledSteel/issues/13)
whether the picture is right now, and which card you have. "It works" helps
just as much as "still broken".

On other cards nothing should look or run differently.

## Changed

- **The lobby server in the download is sturdier** against bad traffic. It is
  still untested in the real world, and we are
  [looking for someone to host one](https://github.com/tokeneffortports/ReCompiledSteel#host-a-lobby-server).

## Downloads

| File | For |
| --- | --- |
| `ReCompiledSteel-windows-x64-0.8.3.zip` | Windows 10 / 11, 64-bit: run RealSteelSetup.exe, then realsteel.exe |
| `ReCompiledSteel-linux-x64-0.8.3.tar.gz` | Linux and Steam Deck: run realsteel-setup, then start.sh |
| `ReCompiledSteel-android-arm64-0.8.3.apk` | Android, arm64: install, then **Install game files** in the app |
| `ReCompiledSteel-mods-0.8.0.zip` | Optional: four robots and their league (public domain, CC0). The same file as in 0.8.0. Needs Add-on 19 or newer |

To update, copy the new files over the old ones. Your saves and settings stay.
To play online, both of you need the same mods, and it is best to use the same version.

You need your own copy of Real Steel from an Xbox 360: the game and its
title update, plus the add-ons if you have them. Third-party licences are in the `licenses`
folder of each download.

## Checksums (SHA-256)

```
f1c9e30d1c4ac7f95183fd290ac8c057e73923b3b34745cd891c408fd32c0fcf  ReCompiledSteel-windows-x64-0.8.3.zip
74c61de6672fd698e087730325d00d666854efb001d733b4f9bcc1015e0518c8  ReCompiledSteel-linux-x64-0.8.3.tar.gz
12c180ad372b0a4c805580cc0430cda08905940725517b6341ee5c5854ff07fd  ReCompiledSteel-android-arm64-0.8.3.apk
3ca7d8b341bdf99e77aa1755df8b195aca8f6cf7b314015697a76c03c5c6aff7  ReCompiledSteel-mods-0.8.0.zip
```

Only download from this page, and compare the checksum if a copy reached you
some other way (`certutil -hashfile <file> SHA256` on Windows, `sha256sum
<file>` on Linux).
