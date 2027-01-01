# ReCompiled Steel 0.8.4

A small release about add-ons.

## Fixed: add-ons the game could not see

Add-ons copied in by hand, instead of with setup, could be there and still not
show up in the game, with nothing to say so. One sign was the garage's Designer
opening only as the sample version although Add-on 01 was there. The game now
repairs this by itself when it starts.

## New: check or add add-ons without installing again

Setup has a **Check or add add-ons...** button on Windows, and asks the same on
Linux. It leaves the game and your saves alone, and:

- shows a checklist of the game, its title update and all 22 add-ons: found,
  missing or incomplete
- repairs the add-ons the game can't see
- adds more add-ons from a folder, skipping the ones you already have

If something is missing in the game, please copy that checklist into your
report: it helps a lot.

On Android the game repairs add-ons when it starts too; the checklist is not in
the launcher.

## Downloads

| File | For |
| --- | --- |
| `ReCompiledSteel-windows-x64-0.8.4.zip` | Windows 10 / 11, 64-bit: run RealSteelSetup.exe, then realsteel.exe |
| `ReCompiledSteel-linux-x64-0.8.4.tar.gz` | Linux and Steam Deck: run realsteel-setup, then start.sh |
| `ReCompiledSteel-android-arm64-0.8.4.apk` | Android, arm64: install, then **Install game files** in the app |
| `ReCompiledSteel-mods-0.8.0.zip` | Optional: four robots and their league (public domain, CC0). The same file as in 0.8.0. Needs Add-on 19 or newer |

To update, copy the new files over the old ones. Your saves and settings stay.
To play online, both of you need the same mods, and it is best to use the same version.

You need your own copy of Real Steel from an Xbox 360: the game and its
title update, plus the add-ons if you have them. Third-party licences are in the `licenses`
folder of each download.

## Checksums (SHA-256)

```
82e0de860b41d45fb156b8d825ead0e8310b2e1a0202d8f1400e4b83a864bf90  ReCompiledSteel-windows-x64-0.8.4.zip
8d795c327dde5ab4d3c78d508c2e6806c699472c67c9cb67db29bcf965d6503e  ReCompiledSteel-linux-x64-0.8.4.tar.gz
af050afa913c3d325adbc39a855b915736a3616b181b80af92b2e3d790927817  ReCompiledSteel-android-arm64-0.8.4.apk
3ca7d8b341bdf99e77aa1755df8b195aca8f6cf7b314015697a76c03c5c6aff7  ReCompiledSteel-mods-0.8.0.zip
```

Only download from this page, and compare the checksum if a copy reached you
some other way (`certutil -hashfile <file> SHA256` on Windows, `sha256sum
<file>` on Linux).
