#!/data/data/com.termux/files/usr/bin/bash
# Builds in Termux one APK with three engines: OpenGothic (libGothic2Notr.so), Gothic II New Balance (submodule nb/,
# libGothic2NotrNB.so) and Gothic 3 (submodule g3/, libgothic3.so). The launcher shows a card for each engine.
# The first run configures CMake with the NDK toolchain of an earlier build of OpenGothic-Android
# (~/OpenGothic-Android/build/android/CMakeCache.txt), as build-g3.sh does.
#
# Usage:  bash scripts/build-termux.sh          - everything
#         bash scripts/build-termux.sh nb       - only rebuild New Balance (then pack the APK)
#         bash scripts/build-termux.sh g3       - only rebuild Gothic 3 (then pack the APK)
#         bash scripts/build-termux.sh og       - only OpenGothic (then pack the APK)
set -e
OUT=/storage/emulated/0/Download
SRC="$(cd "$(dirname "$0")/.." && pwd)"
OG_CACHE=~/OpenGothic-Android/build/android/CMakeCache.txt
B="$SRC/build/android"
export CMAKE_POLICY_VERSION_MINIMUM=3.5
cd "$SRC"

echo "== Submoduly (OpenGothic, New Balance, Gothic 3)"
git submodule update --init --recursive

if [ ! -f "$B/CMakeCache.txt" ]; then
  if [ -f "$OG_CACHE" ]; then
    get() { grep "^$1:" "$OG_CACHE" | head -1 | cut -d= -f2-; }
    ARGS=(-DCMAKE_TOOLCHAIN_FILE="$(get CMAKE_TOOLCHAIN_FILE)" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 -DCMAKE_BUILD_TYPE=Release)
    for k in CMAKE_MAKE_PROGRAM GLSLANGVALIDATOR ANDROID_NDK ANDROID_SDK_ROOT; do
      v="$(get $k)"; [ -n "$v" ] && ARGS+=("-D$k=$v")
    done
  elif [ -n "$ANDROID_NDK" ] && [ -f "$ANDROID_NDK/build/cmake/android.toolchain.cmake" ]; then
    # bez OpenGothic-Android: toolchain z ANDROID_NDK (i opcjonalnie ANDROID_SDK_ROOT)
    ARGS=(-DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 -DCMAKE_BUILD_TYPE=Release -DANDROID_NDK="$ANDROID_NDK")
    [ -n "$ANDROID_SDK_ROOT" ] && ARGS+=(-DANDROID_SDK_ROOT="$ANDROID_SDK_ROOT")
    command -v ninja >/dev/null && ARGS+=(-DCMAKE_MAKE_PROGRAM="$(command -v ninja)")
    command -v glslangValidator >/dev/null && ARGS+=(-DGLSLANGVALIDATOR="$(command -v glslangValidator)")
  else
    echo "Brak $OG_CACHE i brak ANDROID_NDK." >&2
    echo "Uruchom np.: ANDROID_NDK=~/android-ndk ANDROID_SDK_ROOT=~/android-sdk bash scripts/build-termux.sh" >&2
    exit 1
  fi
  echo "== Konfiguracja CMake: ${ARGS[*]}"
  cmake -S . -B "$B" -G Ninja "${ARGS[@]}"
else
  # every run: build.gradle is written by CMake, so changes of CMakeLists.txt only reach the APK after CMake ran again
  echo "== Odswiezam konfiguracje CMake"
  cmake -S . -B "$B"
fi

WHAT="${1:-all}"
has() { ninja -C "$B" -t targets all 2>/dev/null | grep -q "^$1:"; }
if [ "$WHAT" = all ] || [ "$WHAT" = nb ]; then
  if has nb-engine; then echo "== Silnik New Balance"; cmake --build "$B" --target nb-engine -j2
  else echo "!! Brak nb/ - APK bez New Balance"; fi
fi
if [ "$WHAT" = all ] || [ "$WHAT" = g3 ]; then
  if has g3-engine; then echo "== Silnik Gothic 3"; cmake --build "$B" --target g3-engine -j2
  else echo "!! Brak g3/ - APK bez Gothic 3"; fi
fi

echo "== OpenGothic + pakowanie APK"
GRADLE="${GRADLE:-$HOME/gradle-8.9/bin/gradle}"
[ -x "$GRADLE" ] || GRADLE="$(command -v gradle || true)"
[ -n "$GRADLE" ] || { echo "Brak Gradle (~/gradle-8.9 albo pkg install gradle)" >&2; exit 1; }
[ -n "$ANDROID_SDK_ROOT" ] && export ANDROID_HOME="$ANDROID_SDK_ROOT"
"$GRADLE" -p "$B/OpenGothic-apk" --no-daemon --max-workers=2 "-Dorg.gradle.jvmargs=-Xmx3g -Dfile.encoding=UTF-8" assembleRelease
mkdir -p "$OUT"
cp -f "$B/OpenGothic-apk/build/outputs/apk/release/OpenGothic-apk-release.apk" "$OUT/Gothic.apk"
echo "== Gotowe: $OUT/Gothic.apk"
ls -l "$OUT/Gothic.apk"
