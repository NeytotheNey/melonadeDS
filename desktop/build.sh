#!/bin/sh
# Builds melonade-desktop with MSYS2's MinGW-w64 toolchain into build-desktop/ at the repo root (BUILD_DIR to build elsewhere, for example
# when the exe there is running), then makes the download, BUILD_DIR/release/melonadeDS-<version>-windows-x64.zip, from the folder
# BUILD_DIR/release/melonadeDS/: the exe, SDL2.dll, gamecontrollerdb.txt, portable.txt and licenses/ (every library inside the exe and
# SDL2.dll). It runs from there on a PC without MSYS2. Each run deletes that folder first, so keep no settings or games in it.
# Needs (once): pacman -S mingw-w64-x86_64-gcc and SDL2 itself, not sdl2-compat (README.md, Building), plus CMake and Ninja
set -e
cd "$(dirname "$0")/.."
MINGW="${MINGW:-/c/msys64/mingw64}"
BUILD="${BUILD_DIR:-build-desktop}"
export PATH="$MINGW/bin:$PATH"
if grep -qa 'SDL3\.dll' "$MINGW/bin/SDL2.dll"; then
    echo "$MINGW has sdl2-compat, whose SDL2.dll needs SDL3.dll too; install SDL2 itself (desktop/README.md, Building)" >&2
    exit 1
fi
cmake -G Ninja -S desktop -B "$BUILD" -DCMAKE_BUILD_TYPE="${BUILD_TYPE:-Release}" \
    -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ -DCMAKE_PREFIX_PATH="$MINGW"
cmake --build "$BUILD"
echo "built $BUILD/melonade-desktop.exe"
# the desktop's unit tests (README.md, Tests), built with the exe; a failing one stops the script here
"$BUILD/melonade-desktop-tests.exe"

# the release folder, made new so nothing an earlier run wrote gets into the zip, which has the app's versionName (buildSrc AppConfig.kt)
VERSION=$(sed -n 's/.*versionName = "\([0-9.]*\)".*/\1/p' buildSrc/src/main/kotlin/AppConfig.kt)
ZIP="melonadeDS-$VERSION-windows-x64.zip"
OUT="$BUILD/release/melonadeDS"
rm -rf "$OUT"
mkdir -p "$OUT/licenses"
cp "$BUILD/SDL2.dll" desktop/third_party/gamecontrollerdb/gamecontrollerdb.txt "$OUT/"
# without the symbols and the toolchain's debug info
strip -o "$OUT/melonade-desktop.exe" "$BUILD/melonade-desktop.exe"
# the repo's path (as CMake has it) and the home folder's mustn't be in it, as text or as UTF-16
REPO=$(sed -n 's|^CMAKE_HOME_DIRECTORY:INTERNAL=\(.*\)/desktop.*|\1|p' "$BUILD/CMakeCache.txt")
HOME_DIR=$(printf '%s' "${USERPROFILE:-$HOME}" | tr '\\' '/')
if tr -d '\0' < "$OUT/melonade-desktop.exe" | tr '\\' '/' | grep -aiF -e "$REPO" -e "$HOME_DIR"; then
    echo "the exe has a path of this PC in it (above)" >&2
    exit 1
fi
echo "This file makes melonadeDS portable: it keeps its settings and library in this folder. Without it, they go in %APPDATA%\\melonadeDS." \
    > "$OUT/portable.txt"
L="$OUT/licenses"
cp LICENSE "$L/melonadeDS.txt"
cp ACKNOWLEDGEMENTS.md "$L/"
cp melonDS-android-lib/LICENSE "$L/melonDS.txt"
# the app's screen filter shaders the exe embeds (2xBR and HQx are GPL 2 or later, MMPX is MIT)
cp desktop/licenses/shaders.txt "$L/shaders.txt"
cp desktop/licenses/xbrz.txt "$L/xBRZ.txt"
cp "$MINGW/share/licenses/SDL2/LICENSE.txt" "$L/SDL2.txt"
cp desktop/third_party/gamecontrollerdb/LICENSE "$L/SDL_GameControllerDB.txt"
cp desktop/third_party/imgui/LICENSE.txt "$L/Dear-ImGui.txt"
cp desktop/third_party/picojson/LICENSE "$L/picojson.txt"
cp desktop/third_party/sqlite/PUBLIC-DOMAIN.txt "$L/SQLite.txt"
cp desktop/third_party/miniz/LICENSE "$L/miniz.txt"
cp desktop/third_party/lzma/lzma-sdk.txt "$L/LZMA-SDK.txt"
cp desktop/third_party/stb/LICENSE "$L/stb_image.txt"
cp desktop/third_party/nanosvg/LICENSE.txt "$L/nanosvg.txt"
cp desktop/third_party/vulkan-headers/LICENSE "$L/Vulkan-Headers.txt"
cp desktop/third_party/fonts/roboto/OFL.txt "$L/Roboto.txt"
cp desktop/third_party/fonts/jersey10/OFL.txt "$L/Jersey-10.txt"
cp desktop/third_party/fonts/jetbrains-mono/OFL.txt "$L/JetBrains-Mono.txt"
cp desktop/third_party/fonts/material-symbols/LICENSE "$L/Material-Symbols.txt"
cp app/src/main/cpp/lua/LICENSE "$L/Lua.txt"
cp app/src/main/cpp/rcheevos/LICENSE "$L/rcheevos.txt"
cp app/src/main/cpp/enet/LICENSE "$L/ENet.txt"
cp app/src/main/cpp/mgba/LICENSE "$L/mGBA.txt"
cp app/src/main/cpp/mgba/src/third-party/inih/LICENSE.txt "$L/inih.txt"
cp desktop/licenses/libslirp.txt "$L/libslirp.txt"
cp desktop/licenses/imgui-fonts.txt "$L/Dear-ImGui-fonts.txt"
# the parts the core has in its own source
cp melonDS-android-lib/src/teakra/LICENSE "$L/Teakra.txt"
cp melonDS-android-lib/src/dolphin/license_dolphin.txt "$L/Dolphin.txt"
cp melonDS-android-lib/src/blip-buf/license.txt "$L/blip_buf.txt"
cp melonDS-android-lib/src/fatfs/LICENSE.txt "$L/FatFs.txt"
cp melonDS-android-lib/src/tiny-AES-c/unlicense.txt "$L/tiny-AES-c.txt"
cp melonDS-android-lib/freebios/drastic_bios_readme.txt "$L/DraStic-BIOS.txt"
cp desktop/licenses/xxhash.txt "$L/xxHash.txt"
# the compiler's runtime, linked statically
GCC_LICENSES="$MINGW/share/licenses/gcc-libs"
[ -d "$GCC_LICENSES" ] || GCC_LICENSES="$MINGW/share/licenses/gcc" # the folder's name depends on the package's version
cp "$GCC_LICENSES/COPYING.RUNTIME" "$L/GCC-runtime.txt"
cp "$MINGW/share/licenses/crt/COPYING.MinGW-w64-runtime.txt" "$L/MinGW-w64-runtime.txt"
cp "$MINGW/share/licenses/winpthreads/COPYING" "$L/winpthreads.txt"
rm -f "$BUILD/release/$ZIP"
(cd "$BUILD/release" && cmake -E tar cf "$ZIP" --format=zip melonadeDS)
echo "release folder $OUT, zip $BUILD/release/$ZIP"
