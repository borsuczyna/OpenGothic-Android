# The New Balance installer (`NewBalanceMod.exe` + `*.bin`) unpacked without Windows

The launcher can unpack the official installer of Gothic II: New Balance on the phone, so the mod files do not have to be
installed on a PC first. The same unpacker for a PC is `tools/nb_unpack.py` (Python 3.8+, standard library only).

## In the launcher

New Balance card → menu (three dots) → **Unpack the installer (.exe)** → choose `NewBalanceMod.exe` (the files
`NewBalanceMod-1.bin` … `-4.bin` must lie next to it) → choose the font → **Unpack**.

- The files go to a new folder **`NewBalance_mod`** next to the exe.
- It runs in a foreground service with a notification (progress, **Stop**), also with the screen off. It takes a while: about
  10 GB are written.
- Every file is checked against the SHA1 stored in the installer and written only when it matches. A stopped unpacking
  goes on where it stopped: finished files are skipped.
- The folder has only the files of the mod. New Balance also needs Gothic II: copy the files into the folder of Gothic II
  (merge `Data`, `System`, `_work`) and choose it with **Use a folder on the phone**; `NbEngine` writes
  `System/GothicII.ini` by itself.

Files: `NbInstaller.java` (headers, `.bin` files, SHA1, x86 filter), `Lzma1Decoder.java` (LZMA1 decoder, the APK has no
libraries), `NbInstallService.java` (the service), `NbInstallUi.java` (choice of the exe, font, progress, result). They use no
other class of the launcher. `LauncherActivity` only calls `NbInstallUi.addMenu` / `NbInstallUi.onMenu` in `cardMenu` and
`NbInstallUi.onResume` in `onResume`; the manifest has the service `NbInstallService`.

## On a PC

```
python3 tools/nb_unpack.py info    NewBalanceMod.exe          # headers + check of the .bin files
python3 tools/nb_unpack.py list    NewBalanceMod.exe          # what would be unpacked
python3 tools/nb_unpack.py test    NewBalanceMod.exe --max-mb 100   # decompress + SHA1, nothing written
python3 tools/nb_unpack.py extract NewBalanceMod.exe OUTDIR   # unpack
```

Options: `--all` (every file, not only what OpenGothic needs), `--font latin|cyrillic|original`, `--only REGEX`.

## What is selected

37 files, about 10.3 GB: `Data/AB_*.vdf`, one of the three fonts, `_work/data/Video/*.bik`, `_work/data/Presets`,
`System/AB_Translation.lbr`, `_work/data/Scripts/ab_version.txt`. Left out: the DX11 renderer (1419 files), VC++
redistributables, Union, the modding tools, the ini presets of the installer.

## The format

- `NewBalanceMod.exe` is **Inno Setup 6.1 (unicode)** with disk spanning. The exe holds only the headers: the file list,
  sizes, SHA1 and the places in the `.bin` files.
- The data is in **4 slices** `NewBalanceMod-1.bin` … `-4.bin`, each starting with `idska32\x1a` and its size (uint32).
- 1501 chunks, one per file (no solid compression), so one file can be unpacked alone. A chunk may go on into the next slice
  (after its 12-byte header). No encryption.
- A chunk starts with `zlb\x1a`, then: **stored** (e.g. `AB_Meshes.vdf`, `AB_Music.vdf`, `AB_Sounds.vdf`, the videos),
  **LZMA1** (5 bytes of properties, no end marker: `AB_Speech_*`, `AB_Textures_*`, `AB_Worlds`, …), or **LZMA1 + the x86
  call filter** of Inno Setup (exe/dll only, not needed by the launcher).
- Components: `main` (77 files, 10.4 GB), `dx11`, `redist`, `iniReset`, `font\1..3` (one of three fonts).

## Tested

- The real `NewBalanceMod.exe`: headers, file list, components, places in the `.bin` files.
- Synthetic `.bin` files in the same format: stored chunk across two slices, LZMA1, LZMA1 + x86 filter, SHA1 (Python and Java).
- Not yet with the real `.bin` files on a phone. After a compressed chunk there are 15 bytes more than its header says;
  the unpacker reads with a margin and stops at the right size, the SHA1 shows whether that is right.

## Another launcher

`patches/nb-installer.py` is a self-contained patch: it carries every file above and applies them to another checkout of an
OpenGothic Android launcher without git (new classes next to `LauncherActivity.java` in its package, the service and missing
permissions in the manifest, the three calls in `LauncherActivity.java`). `--dry-run` shows what it would change; a second run
changes nothing. `tools/make_nb_installer_patch.py` refreshes the files inside it.
