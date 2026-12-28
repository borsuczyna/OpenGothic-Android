<div align="center">

# OpenGothic Android

**The world of Gothic, in your pocket.**

One native Android app for Gothic, Gothic II, The Chronicles of Myrtana: Archolos, New Balance and Gothic 3.

[![Download APK](https://img.shields.io/badge/Download-APK-2e7d32?style=for-the-badge&logo=android&logoColor=white)](https://github.com/borsuczyna/OpenGothic-Android/releases/tag/release)
[![GitHub Stars](https://img.shields.io/github/stars/borsuczyna/OpenGothic-Android?style=for-the-badge&logo=github)](https://github.com/borsuczyna/OpenGothic-Android/stargazers)
[![Issues](https://img.shields.io/github/issues/borsuczyna/OpenGothic-Android?style=for-the-badge)](https://github.com/borsuczyna/OpenGothic-Android/issues)

![Android 7+](https://img.shields.io/badge/Android-7.0%2B-3DDC84?logo=android&logoColor=white)
![ARM64](https://img.shields.io/badge/ABI-ARM64-555555)
![Vulkan](https://img.shields.io/badge/Vulkan-1.1%2B-A41E22?logo=vulkan)
[![License](https://img.shields.io/badge/License-MIT-blue)](LICENSE)

[Supported games](#supported-games) · [Installation](#getting-started) · [Features](#features) · [Mods](#modding) · [Build](#building-from-source) · [Documentation](#documentation)

</div>

---

OpenGothic Android brings the classic Gothic games and community projects to Android through native engine ports, with a unified game library, mobile-friendly controls and graphics settings. Based on [OpenGothic](https://github.com/Try/OpenGothic), it combines three engines in a single APK rather than relying on a Windows emulator or cloud streaming.

Bring your own game files, install a mod, and explore Khorinis, the Valley of Mines, Archolos or Myrtana directly on your phone.

## Supported games

| Game / mod | Engine | Installation |
| :--- | :--- | :--- |
| **Gothic** (2001) | OpenGothic | Steam, ZIP, existing folder |
| **Gothic II: Night of the Raven** / Gold Edition | OpenGothic | Steam, ZIP, existing folder |
| **The Chronicles of Myrtana: Archolos** (Kroniki Myrtany) | OpenGothic | Steam, ZIP, existing folder |
| **Gothic II: New Balance** | Dedicated New Balance port | Existing folder, ZIP, on-device installer unpacking |
| **Gothic 3** | Dedicated Gothic 3 port | Existing game folder |

Each title has its own library entry. The full Gradle-built APK includes the dedicated New Balance and Gothic 3 engines when their submodules are present.

> [!NOTE]
> Supported means the app provides an engine and installation/launch path for the title. Development and compatibility work are ongoing. This is not a guarantee of full campaign completion, perfect rendering or compatibility with every mod. New Balance and Gothic 3 use their own engines; OpenGothic-specific features and settings should not be assumed to apply to them.

## Features

| | |
| :--- | :--- |
| **Native Android gaming** | ARM64 builds with Vulkan rendering; runs locally on your device. |
| **Unified game library** | Separate game installations, individual launch cards, file import and built-in update notifications. |
| **Touch-first gameplay** | Virtual movement stick, swipe camera, contextual actions, touch menus and inventory management. |
| **Mobile graphics settings** | Adjustable 3D resolution, shadows, effects, FPS limit and interface scaling in the OpenGothic engine. |
| **Steam integration** | Optional account sign-in, game downloads, language, version and addon (DLC) selection and resumable downloads. |
| **Mod library** | Browse and install Gothic I/II community mods from Spine and Sefaris, subject to compatibility. |
| **JavaScript modding** | Import ZIP mods, manage them in the launcher or in-game, and use the built-in developer console. |
| **Save management** | On-screen keyboard, save renaming, overwriting and deletion; accessible save locations where supported. |
| **Mobile conveniences** | Adjustable touch controls, vibration, optional background mode and English, Polish and Russian mobile settings. |

Feature availability depends on the selected engine and APK build.

## Getting started

### Requirements

- Android **7.0 (API 24)** or newer; Android 8.0+ for Steam integration.
- A 64-bit ARM device (`arm64-v8a`) with **Vulkan 1.1** support.
- Original game files from a legitimate installation or an authorized download.
- Enough free storage for the game, any mods and temporary extraction files.

> [!IMPORTANT]
> The APK does not contain the original game data or scripts. You must provide the game files separately. For Gothic II, use the Night of the Raven / Gold Edition installation.

### 1. Install the app

Download the APK from the [release page](https://github.com/borsuczyna/OpenGothic-Android/releases/tag/release), open it on your device and approve the Android installation prompt. Android may ask you to allow installation from your browser or file manager.

### 2. Add your games

Open the app and either sign in to Steam or select **Continue without an account**. Pick a game in the library and follow the relevant instructions below.

<details open>
<summary><b>Gothic / Gothic II / The Chronicles of Myrtana: Archolos</b></summary>

<br>

Choose one of the following:

- **Download** — download the supported game files from Steam using your account, and select the version of the game, the language and the addons (DLC).
- **Import** — select a ZIP containing your existing game installation.
- **A folder on the phone** — select an existing unpacked installation without copying the entire game into app-specific storage.

For ZIP imports, place the installation folders at the root of the archive or inside a single enclosing folder:

```text
Gothic2.zip
├── Data/
├── _work/
└── System/
```

The same structure applies to Gothic and Archolos installations. After the import or download, tap **Play**.

</details>

<details>
<summary><b>Gothic II: New Balance</b></summary>

<br>

**Already installed on a PC?**

1. Copy your complete Gothic II + New Balance installation to your Android device, or import it as a ZIP.
2. On the New Balance card, choose **A folder on the phone** (or the ZIP import option).
3. Select the folder containing the game and the mod's `Data/AB_*.vdf` archives.
4. Tap **Play**. The launcher generates the required `System/GothicII.ini` automatically.

**Installing without a PC?**

1. Put `NewBalanceMod.exe` and its matching `NewBalanceMod-1.bin` through `NewBalanceMod-4.bin` files in the same folder.
2. Open the New Balance card menu → **Unpack the installer (.exe)**.
3. Select the installer, choose a font and start unpacking.
4. Merge the extracted `NewBalance_mod` files into an existing Gothic II installation.
5. Select the resulting game folder on the New Balance card and tap **Play**.

The unpacker verifies extracted files and can resume interrupted extraction. Allow sufficient storage (the extracted mod alone is roughly 10 GB). New Balance also supports importing a PC save through its card menu.

See the [New Balance installer guide](docs/NB_INSTALLER.md) for details and current testing limitations.

</details>

<details>
<summary><b>Gothic 3</b></summary>

<br>

1. Copy your existing Gothic 3 installation (for example, from Steam or GOG) to your Android device.
2. Open the Gothic 3 card and tap **Choose folder**.
3. Grant the storage access required to read the installation.
4. Select the installation folder containing `Data/_compiledMesh.pak` and the remaining game archives.
5. Tap **Play**.

```text
Gothic3/
└── Data/
    ├── _compiledMesh.pak
    └── ... other original game archives
```

The dedicated engine reads the original PAK archives directly. Gothic 3 currently uses folder selection rather than ZIP import or in-app Steam downloads. Its saves and logs are stored in `Gothic3Android/` next to the game data.

</details>

## Controls & performance

The OpenGothic mobile interface is designed for landscape play.

| Control | Action |
| :--- | :--- |
| Left virtual stick | Move the hero |
| Drag on the right side | Rotate the camera |
| Context-sensitive buttons | Interact, fight and perform available actions |
| Touch inventory | Select categories, use, drop or transfer items |
| Settings menu | Customize graphics, interface, controls and system options |

The mobile graphics defaults prioritize performance:

| Setting | Default |
| :--- | :--- |
| 3D rendering resolution | 50% |
| Shadow map resolution | 256 px |
| Screen-space ambient occlusion (SSAO) | Off |
| FPS limit | 30 FPS |

Lowering the internal rendering resolution reduces GPU load while keeping the interface sharp. Performance varies depending on your device and its Vulkan driver. Ray tracing and mesh shading are disabled in the OpenGothic Android build.

By default, the OpenGothic game may close when Android destroys its rendering surface (for example, when switching apps or locking the screen). Enable **Game in the background** under System settings if you want to keep it running across these transitions, subject to Android's process management.

## Modding

### Mods copied from the PC

Copy the `.ini` file of an installed mod to `System` and its `.mod` files to `Data/ModVDF`. The window of **Play** then has the field **Mod** with the list of every mod that has an `.ini` there; the last choice is remembered, and each mod has saves of its own. New Balance is started with its own engine.

### Community mods: Spine & Sefaris

Browse Gothic and Gothic II mods directly from the launcher through its **Spine/Sefaris** entry.

| Catalog | What it offers |
| :--- | :--- |
| [Spine](https://github.com/ClockworkOrigins/Spine) | Gothic I/II mod catalog, descriptions, screenshots, compatibility checks, downloads and launch integration. |
| [Sefaris](https://sefaris.eu) | Polish and other community mods and translations, with supported download sources and local archive/folder imports. |

Install the required base game first. Mod availability in a catalog does not mean that it is compatible with OpenGothic.

Read the [Spine guide](docs/SPINE.md) and [Sefaris guide](docs/SEFARIS.md) for supported formats and installation details.

### JavaScript mods

OpenGothic includes a JavaScript runtime powered by [QuickJS-ng](https://github.com/quickjs-ng/quickjs). Mods can access gameplay APIs, listen for events, work with characters and items, register console commands and store persistent data.

- Install a mod through **Mods → Add a mod (.zip)**.
- Enable or disable automatic loading in the launcher.
- Use the in-game **MODS** menu to start, stop or reset scripts and access the console.
- An optional dialogue reader uses Android text-to-speech.

See the [JavaScript modding API](docs/MODS.md) for manifests, examples and the available APIs.

### Compatibility limitations

- Ikarus and LeGo support is incomplete. Mods depending on these libraries may be blocked or may not work correctly.
- Windows-specific engine extensions such as Union, Ninja, AST and the Gothic DX11 Renderer are not supported by the OpenGothic Android engine.
- New Balance and Gothic 3 use separate ports, with their own compatibility and feature sets.
- See [Ikarus compatibility notes](docs/IKARUS.md) and [Archolos testing notes](docs/ARCHOLOS_TESTING.md) for known limitations.

## Game files, saves & updates

| Data | Location |
| :--- | :--- |
| Imported Gothic / Gothic II / Archolos installations | App-specific storage: `Gothic1/`, `Gothic2/`, `Myrtana/` |
| OpenGothic saves, settings and logs | `Documents/OpenGothic/` with storage permission; otherwise app-internal files |
| New Balance saves and logs | New Balance game folder |
| Gothic 3 saves | `Gothic3Android/saves/` next to the game data |
| Gothic 3 log | `Gothic3Android/Gothic3-log.txt` (with a fallback in Downloads) |

The launcher can play from an existing folder on the phone without duplicating all the game files. Android may require **All files access** for direct folder selection and shared save storage. ZIP import through the Android file picker does not require this broad permission.

Uninstalling the app removes app-specific files. Shared folders such as `Documents/OpenGothic/` and external game folders are not removed automatically. Back up your saves before uninstalling or changing builds.

When a new release is available, the launcher can offer an APK update through Android's package installer. Updates require your confirmation and a matching APK signing key.

## Building from source

The full APK is built with CMake and Gradle.

<details open>
<summary><b>Build dependencies</b></summary>

<br>

| Dependency | Version used by the Android build |
| :--- | :--- |
| JDK | 17 |
| Gradle | 8.9 |
| CMake | 3.22.1 |
| Build system | Ninja |
| Android SDK | Platform 35 |
| Android build-tools | 35.0.0 |
| Android NDK | 27.0.12077973 |
| Host Vulkan SDK | With `glslangValidator` |

Set `JAVA_HOME`, `ANDROID_HOME` and `VULKAN_SDK`. Add Gradle, Ninja and the host Vulkan SDK's `glslangValidator` to `PATH`.

</details>

Clone the repository with all submodules:

```sh
git clone --recurse-submodules https://github.com/borsuczyna/OpenGothic-Android.git
cd OpenGothic-Android
```

For an existing checkout, run `git submodule update --init --recursive`.

Configure and build the release APK (replace `/path/to/ndk` with your NDK path):

```sh
cmake -S . -B build/android -G Ninja -DCMAKE_TOOLCHAIN_FILE=/path/to/ndk/build/cmake/android.toolchain.cmake -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 -DCMAKE_BUILD_TYPE=Release
cmake --build build/android --target OpenGothic-apk
```

Output:

```text
build/android/OpenGothic-apk/build/outputs/apk/release/OpenGothic-apk-release.apk
```

Use `-DCMAKE_BUILD_TYPE=Debug` for a debuggable build.

### Engine architecture

```mermaid
flowchart TD
    L["Android launcher"] --> A["OpenGothic"]
    L --> B["New Balance port · nb/"]
    L --> C["Gothic 3 port · g3/"]
    A --> D["Gothic / Gothic II / Archolos"]
    B --> E["Gothic II: New Balance"]
    C --> F["Gothic 3"]
```

The New Balance engine (`libGothic2NotrNB.so`) and Gothic 3 engine (`libgothic3.so`) are bundled as separate native libraries and run in separate Android processes. Gothic 3 is built using this repository's Tempest dependency. Missing engine submodules result in the corresponding game cards being omitted.

The alternative [android/build-apk.sh](android/build-apk.sh) script packages the core OpenGothic engine without Gradle, Steam integration or the dedicated New Balance/Gothic 3 engines.

See the [Android developer guide](android/README.md) for detailed build, ADB and logging instructions.

## Reporting issues

Found a crash, rendering problem or broken quest? Open an [issue](https://github.com/borsuczyna/OpenGothic-Android/issues) with:

- App version, device model, GPU and Android version.
- Game or mod name and version.
- Steps to reproduce, expected and actual behavior.
- Relevant logs, screenshots or a short video.

For OpenGothic, when using shared storage:

```sh
adb shell cat /sdcard/Documents/OpenGothic/log.txt
```

For a debug APK using internal storage:

```sh
adb shell run-as org.opengothic.mobile cat files/log.txt
```

For Gothic 3, use **Share the log of the game** from its library card menu.

## Documentation

| Guide | Description |
| :--- | :--- |
| [Android developer guide](android/README.md) | Build, launcher, game data, controls, storage and troubleshooting |
| [New Balance installer](docs/NB_INSTALLER.md) | Extract the mod installer without Windows |
| [Spine integration](docs/SPINE.md) | Mod downloads and compatibility checks |
| [Sefaris integration](docs/SEFARIS.md) | Mod sources, formats and imports |
| [JavaScript modding](docs/MODS.md) | Mod format, runtime and API |
| [Ikarus compatibility](docs/IKARUS.md) | Engine extension limitations |
| [Archolos testing](docs/ARCHOLOS_TESTING.md) | Compatibility work and manual verification notes |

## Credits & license

This project builds on the work of the Gothic community and the contributors to:

- [Try/OpenGothic](https://github.com/Try/OpenGothic) — the original open-source engine reimplementation.
- [Try/Tempest](https://github.com/Try/Tempest) — rendering and platform framework.
- [matixds99/OpenGothic-Android](https://github.com/matixds99/OpenGothic-Android) — dedicated New Balance engine port.
- [matixds99/Gothic-3-Android](https://github.com/matixds99/Gothic-3-Android) — dedicated Gothic 3 engine port.
- [Clockwork Origins / Spine](https://github.com/ClockworkOrigins/Spine) and [Sefaris](https://sefaris.eu) — community mod catalogs.

The code of this repository is distributed under the [MIT License](LICENSE), except for the parts that keep a license of their own: `common/bink` (LGPL 2.1 or later, from FFmpeg), `shader/antialiasing/cmaa2` (Apache 2.0, Intel), the submodules and the libraries of the Android application. The whole list with the texts of the licenses is in [android/launcher-assets/licenses](android/launcher-assets/licenses) and in the launcher under **☰ → About, privacy, licenses**.

### Legal notice

- This is an unofficial, free project made by fans. It is not connected with, supported or approved by THQ Nordic, Piranha Bytes, the authors of The Chronicles of Myrtana: Archolos, the authors of New Balance, Valve (Steam) or any other owner of the games and brands named here. The names only say which files the application can open; the trademarks belong to their owners.
- You need your own, legal copy of every game. The application does not contain the files of the games or of the mods. Do not share the files of the games.
- The sign-in to Steam uses [JavaSteam](https://github.com/Longi94/JavaSteam), a library that Valve has neither made nor approved. It is optional: the games can also be imported from a ZIP or played from a folder.
- The application has no server of its own and sends no statistics. What it keeps on the phone and which services it connects to is described in the launcher under **Privacy**.

### Informacja prawna (PL)

- To nieoficjalny, darmowy projekt fanów. Nie jest powiązany z THQ Nordic, Piranha Bytes, autorami Kronik Myrtany: Archolos, autorami New Balance, Valve (Steam) ani innymi właścicielami wymienionych tu gier i marek, a żaden z nich go nie wspiera ani nie zatwierdził. Nazwy mówią tylko, czyje pliki aplikacja potrafi otworzyć; znaki towarowe należą do ich właścicieli.
- Do każdej gry potrzebna jest własna, legalna kopia. Aplikacja nie zawiera plików gier ani modów. Nie udostępniaj plików gier innym.
- Logowanie do Steam używa JavaSteam, biblioteki, której Valve nie stworzyło ani nie zatwierdziło. Jest opcjonalne: gry można też zaimportować z pliku ZIP albo uruchomić z folderu.
- Aplikacja nie ma własnego serwera i nie wysyła statystyk. Co zapisuje na telefonie i z czym się łączy, opisuje w launcherze zakładka **Prywatność**.

---

<div align="center">

**See you in the Colony.**

[Download OpenGothic Android](https://github.com/borsuczyna/OpenGothic-Android/releases/tag/release) · [Report a bug](https://github.com/borsuczyna/OpenGothic-Android/issues) · [Upstream OpenGothic](https://github.com/Try/OpenGothic)

</div>
