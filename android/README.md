# Android

An ARM64 APK using Tempest's Android backend. Requires Android 7 (API 24) and Vulkan 1.1. By default Android window destruction closes the application, including when backgrounding or locking destroys its surface, so save the game before switching applications. With **Game in the background** (settings, System, off by default) the game stays: drawing stops until a new window and swapchain come, and the sound output is paused (`AndroidApi::setKeepInBackground`, `SoundDevice::pauseOutput`).

The application has a launcher (`android/java`) that imports the game files and starts the native `GameActivity` (or `NbGameActivity` for New Balance, see below; both extend `EngineActivity`). Controls are drawn and handled by the engine, see `common/utils/androidinput.cpp`.

## Build

Install JDK 17, Gradle 8.9, CMake 3.22.1 or newer, Ninja and the Android SDK with SDK 35, build-tools 35.0.0, NDK 27.0.12077973 and SDK CMake 3.22.1. Set `JAVA_HOME`, `ANDROID_HOME` and `VULKAN_SDK`. Put Gradle, Ninja and the host Vulkan SDK's `glslangValidator` on `PATH`. Vulkan headers come from the host SDK; Android links the NDK's Vulkan loader.

Clone this fork with `git clone --recursive https://github.com/borsuczyna/OpenGothic-Android.git` and enter `OpenGothic-Android`, or run `git submodule update --init --recursive` in an existing checkout. The submodule `nb/` is the engine of New Balance: the APK target builds it too (an `ExternalProject` in `CMakeLists.txt`, output `build/android/nb-jni`), so the first build takes longer; without the submodule the APK has no New Balance. Replace `/path/to/ndk` below with the NDK installation directory. The same commands work in PowerShell and a Linux shell.

```sh
cmake -S . -B build/android -G Ninja -DCMAKE_TOOLCHAIN_FILE=/path/to/ndk/build/cmake/android.toolchain.cmake -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 -DCMAKE_BUILD_TYPE=Release
cmake --build build/android --target OpenGothic-apk
```

APK: `build/android/OpenGothic-apk/build/outputs/apk/release/OpenGothic-apk-release.apk`. Use `-DCMAKE_BUILD_TYPE=Debug` for a debuggable APK under `outputs/apk/debug/OpenGothic-apk-debug.apk`. Desktop builds do not invoke the APK helper or require Android tools.

`android/build-apk.sh` builds a signed APK with the tools of the Android SDK only, without Gradle. See the comment in the script for its options.

## Launcher

The first screen is the login to Steam (`SteamLoginActivity`) when nobody is signed in; "Continue without an account" goes to the library and the games are imported from a ZIP then. The library (`LauncherActivity`) has a card for Gothic, Gothic II, The Chronicles of Myrtana and Gothic II: New Balance: **Play** when the game is installed, **Download** when the account owns it, **Import** otherwise. The games live next to each other (`Gothic1`, `Gothic2`, `Myrtana` in the files of the application), the one that is played is written to `game.txt` for the engine. The covers are in `android/launcher-assets/covers` (assets of the APK); they are own 3D scenes, rendered by `tools/launcher_covers.py` with Blender, do not put the box art or the logos of the games there.

**Spine** in the header opens the database of Gothic mods of [Spine](https://github.com/ClockworkOrigins/Spine): browse, download into `Gothic1`/`Gothic2`, play. Mods that use Ikarus or LeGo get a yellow "Ikarus/LeGo: partial" warning, as the support is incomplete. See [docs/SPINE.md](../docs/SPINE.md). **Sefaris** next to it opens the catalog of [sefaris.eu](https://sefaris.eu) (mostly Polish mods): a mod is installed from a file on Google Drive, a ZIP file or an unpacked folder and played like a Spine mod, see [docs/SEFARIS.md](../docs/SEFARIS.md). The screens are landscape in both directions (userLandscape): with the auto-rotate of the phone switched on they turn by 180 degrees with the phone, so a pad that is clamped to the phone the other way up can be used; when the rotation is locked the screen stays.

The launcher asks GitHub for the release of the repository at the start (`UpdateCheck.java`): when the version in the name of the release is higher than the `VERSION_NAME` of the application (`add_android_apk` in `CMakeLists.txt`), "Update available" shows in the header and opens the page of the release. Raise the version there with every release.

The launcher offers the update once for every version (the chip stays for later) and opens the link of the first `.apk` of the release in the browser: the browser downloads it, the player opens it from the notification and Android installs it. The launcher has no permission to install packages and installs nothing itself: Google Play Protect blocked it as a harmful application while it did. Attach the APK to the release; it has to be **signed with the same key** as the installed one, or the system refuses it with the reason.

## Custom GPU drivers

On a phone with Adreno (`/dev/kgsl-3d0`) or Mali (`/dev/mali0`), 64-bit, with Android 9 or newer, the player can run the games on a Vulkan driver of their own, Turnip or PanVK of Mesa: the launcher menu, GPU driver, takes a `.zip` package as the emulators have them (`meta.json` with `libraryName`, and the library), keeps it in `files/gpu/drivers` and lets the player choose the driver and the games that use it (OpenGothic, New Balance, Gothic 3: one driver is not as good in every engine). `GpuDriver.java` sets the environment before the engine starts (`EngineActivity`), the engine loads the driver with libadrenotools (`patches/tempest-gpu-driver.patch`). The two hooks of libadrenotools (`libmain_hook.so`, `libhook_impl.so`, target `gpu-hooks`) are in the APK and copied out to `files/gpu/hooks`, because the libraries of the APK stay packed. When a game with a custom driver ends within 20 seconds of its start without closing itself, the launcher takes the driver of the phone again and says so. For Mali only the builds of PanVK that talk to the kernel driver of Arm (kbase) work, the usual one needs a kernel driver that phones do not have; they are experimental and were not tested here.

## New Balance

Gothic II: New Balance is played with the engine of the author of its port ([matixds99/OpenGothic-Android](https://github.com/matixds99/OpenGothic-Android), branch `touch-ui`), the submodule `nb/`. It is built as `libGothic2NotrNB.so` and started by `NbGameActivity` in its own process (`:nb`), so the two engines never share a process; the other games keep this engine. The port's history of changes is `nb/CHANGELOG.md`. To update it, move the submodule to a newer commit of that branch.

The card is shown when the library is in the APK (`NbEngine.packaged`). The folder is a Gothic II installation with the volumes of the mod (`Data/AB_*.vdf`), chosen with **A folder on the phone** or imported from a ZIP. Before every start `NbEngine.prepare` writes `System/GothicII.ini` from the template `android/launcher-assets/nb/GothicII.ini` with the `AB_*.vdf` volumes that the folder has (template order first); an ini that is not the one of the mod is kept as `GothicII.ini.bak`, and a folder without `Data/AB_Scripts.vdf` gets a message instead of a start. `game.txt` gets the absolute path of the folder, which is also the work folder of this engine: its saves and logs are there. **Import a save from the PC** in the menu of the card copies a `savegameN` folder to `Saves/import`.

## Gothic 3

Gothic 3 is played with the Android port [matixds99/Gothic-3-Android](https://github.com/matixds99/Gothic-3-Android) (branch `dev`), the submodule `g3/`. It is a Tempest engine of its own that reads the `.pak` archives of Gothic 3 at run time; it is not OpenGothic and shares no code with it (both have their own `main()` and classes such as `World` and `Viewer`, so they cannot be one library). It is built as `libgothic3.so` and started by `Gothic3GameActivity` in its own process (`:g3`), like New Balance; the APK holds three libraries and only one is ever loaded in a process. The port is built with the Tempest of this repository (`lib/Tempest`, the same commit that the port names, patched by `cmake/tempestpatch.cmake`): `CMakeLists.txt` passes `-DG3_TEMPEST_DIR=lib/Tempest -DG3_TEMPEST_PATCHED=ON` to its project (an `ExternalProject`, `g3-engine`, output `build/android/g3-jni`), so Tempest is compiled for it once more but not cloned again. The card is shown when the library is in the APK (`Gothic3Engine.packaged`); a checkout without the submodule has no Gothic 3.

The folder is a copy of the Gothic 3 installation of the PC, chosen with **Choose folder** (or **A folder on the phone** in the menu of the card): it is accepted when it, or its `Data` subfolder, has `_compiledMesh.pak` (`Gothic3Engine.dataFolder`). There is no ZIP import or download: the game is too big for a copy and Steam is not offered for it here. Before every start `Gothic3Engine.prepare` writes the path of `Data` to `g3path.txt` in the files of the application, which is where the port looks for it (`findData` in `src/main.cpp` of the port, `AndroidApi::externalDataPath`). The access to all the files is needed, as for any folder of the phone. The port writes its log to `<folder>/Gothic3Android/Gothic3-log.txt` (and to `Download/Gothic3-log.txt` when that folder cannot be written) and its saves to `Gothic3Android/saves`, so they stay when the application is removed; **Share the log of the game** in the menu of the card sends that log. The cover of the card is drawn (`Gothic3Engine.cover`), no art of the game is in the APK.

`build-apk.sh` builds the library of OpenGothic only, like for New Balance: Gothic 3 comes with the Gradle build (`cmake --build build/android --target OpenGothic-apk`).

## Steam

The login is the one of the client of Steam, with the library [JavaSteam](https://github.com/Longi94/JavaSteam) (published under the MIT license, a port of SteamKit2; not a product of Valve); `SteamSession.java` is the only place that uses it, the launcher reaches it by names (`SteamBridge`). The password goes to Steam only (the library encrypts it) and is not kept. The session is a refresh token, kept encrypted with a key of the Android Keystore (`SteamStore`); signing out deletes it. A download asks for the language of the game, then it is a foreground service with a notification (`SteamDownloadService`); it takes the Windows files of that language into `<folder>.download` and moves them when the game is whole, and it goes on from what is on the disk after an interruption.

**Download** first asks Steam for the versions of the game (the "betas" of its properties in Steam, `SteamApp`), then for the language and for the addons (DLC) that this version has; an addon that is not on the account cannot be marked, a free one has to be added in the shop of Steam first. The version `v1.2.11` of The Chronicles of Myrtana is the last one before 2.0. The packages are given to the library one by one, because on its own it takes a package that the chosen version does not have from the usual version. The first version is in `<folder>`, the others next to it in `<folder>@<version>`, with what was downloaded in `opengothic-steam.txt`; with more than one of them **Play** asks which one. **Version and addons (Steam)** in the menu of the card downloads another version or adds an addon to the installed one: only the files of the addon are downloaded then.

The libraries come with the Gradle build (`DEPENDENCIES` in `CMakeLists.txt`). `build-apk.sh` has none: it leaves the Steam classes out and the launcher works without Steam. JavaSteam needs Android 8 (`java.time`): on Android 7 the launcher has no Steam.

### Licenses

**☰ → About, privacy, licenses** (`AboutActivity`) says what the application is, what it keeps and sends, and shows the licenses of everything that is in the APK. The list is `android/launcher-assets/licenses/index.json`, the texts lie next to it. A new library needs an entry there; `python tools/check_licenses.py` says what is missing. FFmpeg (the Bink decoder) and OpenAL Soft are under the LGPL: whoever gets an APK has to be able to get the source code of exactly that APK, so give away only builds of commits that are pushed.

The icon of the application is an own scene, rendered by `tools/launcher_icon.py` with Blender. No mask, logo or picture of the games goes into it.

## Game files

Use legally owned installations of Gothic, Gothic II: Night of the Raven and The Chronicles of Myrtana, any of them or all. No game files are included in the APK. The launcher keeps a folder for each (`Gothic1`, `Gothic2`, `Myrtana` in the files of the application), chooses one and writes its name to `game.txt`, the engine starts that one.

Make a ZIP of the installation: `Data`, `_work` and `System` have to be at the root of the archive, or in a single folder in it. Choose **Import game files** in the launcher; the files are copied to the app-specific storage, no storage permissions are needed.

Or play from a folder that already is on the phone, without copying it: **Import** (or the menu of the card) > **A folder on the phone**. The launcher asks once for the access to all the files (Android 11 and newer: *All files access* in the settings; older versions: the storage permission), lists the folders and takes the one that has `Data`, `_work` and `System`. The game is played from there (the full path is the first line of `game.txt`, the engine falls back to the folders of the launcher when it is gone), the saves stay in the work folder (below), and the folder is never changed or deleted by the launcher: the menu of the card only has **Stop using this folder**.

Alternatively, copy the installation root with adb. `Data`, `_work` and `System` must be directly inside `Gothic2`.

```sh
adb install -r build/android/OpenGothic-apk/build/outputs/apk/release/OpenGothic-apk-release.apk
adb shell mkdir -p /sdcard/Android/data/org.opengothic.mobile/files/Gothic2
adb push "/path/to/Gothic II/." /sdcard/Android/data/org.opengothic.mobile/files/Gothic2/
adb logcat -s app AndroidRuntime DEBUG
```

Logs, saves and writable settings use the work folder: `Documents/OpenGothic` when the app has the access to all files (Android 11 and newer; the storage permission on older ones), otherwise the app's internal files directory. The launcher asks for the access once; the first time `WorkDir` copies the files of the internal directory to `Documents/OpenGothic` (they stay as a copy) and from then on writes the folder as the third line of `game.txt`, which the engine uses as its working directory (`InstallDetect::androidWorkPath`, which falls back to the internal directory when the folder cannot be written). Uninstalling removes the app's directories, not `Documents/OpenGothic`. Ray tracing and mesh shading are disabled for this Android build.

Read the file log with `adb shell cat /sdcard/Documents/OpenGothic/log.txt`, or, without the access to all files and with a debug APK, `adb shell run-as org.opengothic.mobile cat files/log.txt`.

## Touch controls

- Left stick moves the hero, dragging the right side of the screen rotates the camera.
- Actions that are not possible at the moment (attack without a weapon, spells without mana, sneaking before it is learned, ...) are hidden or dimmed.
- Menus are scrolled with swipes. A selection is confirmed only with an explicit button, never by a gesture.
- Inventory has item categories, direct selection and use/drop/transfer buttons.
- The gear in the main menu opens the mobile settings page: two columns of groups (Graphics, Interface, Controls, System) with the value on the right and switches for on/off options (`buildSettings` in `common/ui/mobilecontrolsmodel.cpp`, drawn in `common/utils/androidinput.cpp`): button size, 3D resolution, shadows, SSAO, FPS limit, joystick deadzone, camera sensitivity, Game in the background and more. They are stored in the `[MOBILE]` section of the ini file; the Android defaults are 50% resolution, 256 shadow map, no SSAO and 30 FPS. Existing saved preferences are preserved. 3D resolution cycles through 25%, 50%, 75% and 100%; 25% uses one sixteenth of the native pixel count while the interface stays at full resolution. Shadow quality cycles through off, 128, 256, 512, 1024 and 2048.

Android retains the renderer's frustum and HiZ occlusion culling. It also skips static object details smaller than two internal render pixels and shadow casters smaller than one shadow texel. Terrain, skinned characters, morph animations and water are exempt from the extra size culling. Vegetation outside the camera and both active shadow views skips CPU wind matrix updates and uploads; it resumes at the current animation time on reentry. Fog LUTs use half the width and height (one quarter of the scattering rays and storage), keeping the depth samples and distance unchanged. The lower fog resolution and extra size culling are Android-specific.

Particle simulation continues normally, but Android uploads and draws only live particles that intersect the camera or an active shadow view. Decals keep their static upload path, trails keep their full segments, and dynamic particle/trail buffers reuse their capacity as counts change. The point-light vertex shader also tests near-plane intersections using projected box extents instead of transforming eight corners per vertex.

The Gothic visibility options now affect rendering immediately, without restarting or resizing the window. `[PERFORMANCE] sightValue` uses the menu's 20% steps (0 = 20%, 4 = 100%, 14 = 300%); this engine maps 100% to a 250-metre landscape far plane. `[ENGINE] zVobFarClipZScale` controls a separate object range (100 metres at 1x), capped by landscape visibility. Vanilla multiplier values and Myrtana's indexed percentage choices are handled separately using the loaded menu's labels. Model bounds, including scale and wind, keep large objects visible while any part remains in range. The object limit is applied to the HiZ, main and conventional shadow passes; Android also avoids wind/morph uploads for objects outside the active views or range. AI, collision and animation events continue normally. Per-zone Vob far-plane overrides remain unsupported.

CPU instance uploads wait on a completion condition instead of spinning, wakeups use a predicate, and unchanged bone matrices no longer mark GPU blocks dirty. Disabled conventional shadow views skip their global-buffer uploads and copy dispatches. Freed cluster ranges use the smallest suitable hole to reduce fragmentation.
Changing unrelated settings no longer reallocates shadow maps; existing maps are reused until their size or rendering method requires a different allocation.

The original Gothic graphics sliders are also applied by the renderer. Texture quality (`INTERNAL/texDetailIndex`, 0..1) selects full, half, quarter or one-eighth world texture dimensions. Existing compressed mipmaps stay compressed; fonts, menus and document images keep their original resolution. Changes reload cached world textures and refresh descriptors before recording the next frame; this can briefly pause rendering. BC textures without smaller mipmaps retain their original dimensions. Model detail (`PERFORMANCE/modelDetail`, 0..1) controls distance-based progressive LOD thresholds, with object radius taken into account. MRM attachments and skinned models use two reduced levels from their native wedge collapse maps; nearby objects retain full detail, and higher quality moves transitions farther away. Depth and conventional shadow passes select the same geometry. Morph meshes, terrain and assets without valid collapse maps retain full detail. Collision and ray-traced geometry retain the original mesh. LODs add shared mesh storage at loading time and avoid reloading models when the slider changes.

The state machine of the controls has no Android dependencies and is tested on the host:

```sh
c++ -std=c++17 -I common android/tests/controls_test.cpp common/ui/mobilecontrolsmodel.cpp -o controls_test && ./controls_test
```

## Saves

The load and save screens of the touch UI list every `save_slot_N.sav` of the game (there is no limit of the slots), the newest first. A new save is named after the journal topic that has changed last, the name can be changed on the screen (the keyboard of the screen has capital and Polish letters), a save can be renamed, overwritten and deleted. The list shows the chapter and the level of the hero, saves made before this have only the date and the play time. The options are one screen too: the categories on the left, the chosen menu on the right. The launcher can export all saves to a ZIP and import that ZIP later. Import offers two modes: overwrite files whose slot names match, or add every imported save into a new, unused slot so existing saves remain untouched. The target button holds a lock on an enemy while a weapon is drawn: the hero stays turned to it all the time (the turn input of the stick becomes a step to the side, so the hero goes around the target) until the button releases it, the weapon is put away, or the target is out of range or dead (the lock then goes to the next enemy in range). The **Auto lock** option of the settings (off by default) takes the lock by itself when a weapon is drawn: the enemy or the opponent of a duel (a character that attacks the hero) nearest to the center of the view, never a peaceful character. The hero is not hurt by a fall of up to 7 meters and does not go into the deep fall before it; the damage counts only the vertical speed, so a run or a jump forward does not make a drop look higher.

## Icons

The icons of the controls are 128x128 RGBA PNG files in `android/assets/touch-icons`. They are embedded into the binary by `android/assets/CMakeLists.txt` and decoded at startup. `IconFiles` in `common/utils/androidinput.cpp` lists them in the order of `AndroidInput::Icon`.
