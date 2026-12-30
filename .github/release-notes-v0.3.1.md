# ReCompiled Steel 0.3.1

A small update to 0.3.0 with two fixes. Everything new in 0.3.0 is listed in
[its notes](https://github.com/tokeneffortports/ReCompiledSteel/releases/tag/v0.3.0).

## Fixed

- **A robot could show another robot's lights.** After scrolling through the
  robots, the one you stopped on sometimes kept the glowing parts of one you
  had passed, such as a bright patch on its chest. This could happen to any
  robot.
- **Fighters imported from Pacific Rim: panels that glowed all the time.**
  Some lights that are separate from the always-on ones, such as those on
  Gipsy Danger's sword, were imported as permanently lit.

**If you have already imported the Pacific Rim fighters, import them again**
after updating: use **Import fighters** in the setup program or the Android
launcher, as you did the first time. The new import replaces the old one. The
glowing panels stay until you do.

## Downloads

| File | For |
| --- | --- |
| `ReCompiledSteel-windows-x64-0.3.1.zip` | Windows 10 / 11, 64-bit: run RealSteelSetup.exe, then realsteel.exe |
| `ReCompiledSteel-linux-x64-0.3.1.tar.gz` | Linux and Steam Deck: run realsteel-setup, then start.sh |
| `ReCompiledSteel-android-arm64-0.3.1.apk` | Android, arm64: install, then **Install game files** in the app |
| `ReCompiledSteel-mods-0.3.1.zip` | Optional: the ANGLER and QUILLBACK robots (public domain, CC0) |

You need your own copy of Real Steel from an Xbox 360: the game and its
title update, plus the add-ons if you have them. Third-party licences are in the `licenses`
folder of each download.

## Checksums (SHA-256)

```
85b5cd5617f0fc93342a71315b95904383269918bfa25fc6590d52c85d0e2001  ReCompiledSteel-windows-x64-0.3.1.zip
8bf9a3691fe9e79045389d42e8afa413bf4d85734be7fdc1b20ee0769a4de1b1  ReCompiledSteel-linux-x64-0.3.1.tar.gz
46b22a96fca2b1dadf5123a5cda985b5d8a92fb18641ee8d4270bc6cd4efe462  ReCompiledSteel-android-arm64-0.3.1.apk
539941ac16a80f847b3deff8a2bcedd328db534fc0d61d7182907f5343fb07e6  ReCompiledSteel-mods-0.3.1.zip
```

Only download from this page, and compare the checksum if a copy reached you
some other way (`certutil -hashfile <file> SHA256` on Windows, `sha256sum
<file>` on Linux).
