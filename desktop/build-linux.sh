#!/usr/bin/env bash
# Builds melonade-desktop on Linux (Release, Ninja) into build-desktop-linux/ at the repo root. It checks the tools and libraries first; when
# one is missing it prints the install command for this distro and stops (it never runs sudo); on SteamOS, whose root is read-only, it
# builds in a podman container instead. Runs from any folder.
#
#   desktop/build-linux.sh            the Linux build
#   desktop/build-linux.sh --test     the Linux build, then the desktop's unit tests (the exit code is theirs)
#   desktop/build-linux.sh --windows  the MinGW-w64 cross build into build-desktop-windows/: the exe with SDL2.dll next to it
#   desktop/build-linux.sh --install [PREFIX]  the Linux build, then installed into PREFIX (~/.local by default)
#   desktop/build-linux.sh --check    only prints the install command for what's missing (install.sh runs it)
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: desktop/build-linux.sh [--test] [--install [PREFIX]] | --windows | --check

Builds melonade-desktop (Release) into build-desktop-linux/ at the repo root.
On SteamOS the build runs in a podman container, made on the first run (it needs
the network and about 2 GB of disk); --windows isn't supported there.

  --test     also build and run the tests (melonade-desktop-tests and
             melonade-desktop-core-tests); the exit code is theirs
  --windows  cross build for Windows with MinGW-w64 into build-desktop-windows/
             (melonade-desktop.exe with SDL2.dll next to it); no tests are run
  --install [PREFIX]
             also install into PREFIX (~/.local by default): the binary in bin/,
             its fonts and controller mappings in share/melonadeDS/, the icon and
             the menu entry in share/icons/ and share/applications/
  --check    build nothing; print the command that installs the missing packages, or
             nothing when none is missing or on SteamOS
  --help     show this text
EOF
}

TEST=0
WINDOWS=0
CHECK=0
INSTALL=""
while [ $# -gt 0 ]; do
    case "$1" in
        --test) TEST=1 ;;
        --windows) WINDOWS=1 ;;
        --check) CHECK=1 ;;
        --install)
            INSTALL="$HOME/.local"
            # the next argument is the prefix unless it's an option
            if [ $# -gt 1 ] && [[ "$2" != -* ]]; then
                # a relative prefix is from the folder the script was started in (it changes folder below)
                case "$2" in
                    /*) INSTALL="$2" ;;
                    *) INSTALL="$PWD/$2" ;;
                esac
                shift
            fi ;;
        --help|-h) usage; exit 0 ;;
        *) echo "unknown option: $1" >&2; usage >&2; exit 2 ;;
    esac
    shift
done
if [ "$WINDOWS" = 1 ] && { [ "$TEST" = 1 ] || [ "$CHECK" = 1 ] || [ -n "$INSTALL" ]; }; then
    echo "--test, --check and --install are for the Linux build; the Windows build can't run or install here" >&2
    exit 2
fi

cd -P "$(dirname "$0")/.."

# the distro family, from /etc/os-release: arch, debian, fedora, suse, or empty when unknown
FAMILY=""
if [ -r /etc/os-release ]; then
    # shellcheck disable=SC1091
    . /etc/os-release
    for id in ${ID:-} ${ID_LIKE:-}; do
        case "$id" in
            arch) FAMILY=arch ;;
            debian|ubuntu) FAMILY=debian ;;
            fedora) FAMILY=fedora ;;
            suse|opensuse*) FAMILY=suse ;;
        esac
        [ -n "$FAMILY" ] && break
    done
fi

# The package that gives each tool or pkg-config name, per family: "arch debian fedora suse"
declare -A PACKAGES=(
    [cmake]="cmake cmake cmake cmake"
    [ninja]="ninja ninja-build ninja-build ninja"
    [pkg-config]="pkgconf pkg-config pkgconf-pkg-config pkg-config"
    [cc]="gcc gcc gcc gcc"
    [c++]="gcc g++ gcc-c++ gcc-c++"
    [sdl2]="sdl2-compat libsdl2-dev SDL2-devel SDL2-devel"
    [libcrypto]="openssl libssl-dev openssl-devel libopenssl-devel"
    [egl]="libglvnd libegl-dev libglvnd-devel Mesa-libEGL-devel"
    [glesv2]="libglvnd libgles-dev libglvnd-devel Mesa-libGLESv2-devel"
    [libsystemd]="systemd-libs libsystemd-dev systemd-devel systemd-devel"
    [x11]="libx11 libx11-dev libX11-devel libX11-devel"
    [x86_64-w64-mingw32-gcc]="mingw-w64-gcc - mingw64-gcc mingw64-cross-gcc"
    [x86_64-w64-mingw32-g++]="mingw-w64-gcc - mingw64-gcc-c++ mingw64-cross-gcc-c++"
    [x86_64-w64-mingw32-gcc-posix]="- gcc-mingw-w64-x86-64-posix - -"
    [x86_64-w64-mingw32-g++-posix]="- g++-mingw-w64-x86-64-posix - -"
    [x86_64-w64-mingw32-windres]="mingw-w64-binutils binutils-mingw-w64-x86-64 mingw64-binutils mingw64-cross-binutils"
    [curl]="curl curl curl curl"
    [libcurl]="curl libcurl4-openssl-dev libcurl-devel libcurl-devel"
    [libsecret-1]="libsecret libsecret-1-dev libsecret-devel libsecret-devel"
    [fontconfig]="fontconfig libfontconfig-dev fontconfig-devel fontconfig-devel"
    [libwebp]="libwebp libwebp-dev libwebp-devel libwebp-devel"
    [libwebpdemux]="libwebp libwebp-dev libwebp-devel libwebp-devel"
    [libdrm]="libdrm libdrm-dev libdrm-devel libdrm-devel"
)

# Puts the packages that give the names (the arguments after the first, the family's column in PACKAGES) in PKGS, each once
packages() {
    local index="$1" name row
    shift
    PKGS=()
    for name in "$@"; do
        read -ra row <<< "${PACKAGES[$name]}"
        [[ " ${PKGS[*]} " == *" ${row[$index]} "* ]] || PKGS+=("${row[$index]}")
    done
}

# Prints the install command for the missing names (the arguments) and stops
missing() {
    local index command
    case "$FAMILY" in
        arch) index=0 ;;
        debian) index=1 ;;
        fedora) index=2 ;;
        suse) index=3 ;;
        *)
            echo "Missing (tools, or pkg-config names for libraries): $*" >&2
            echo "Install the packages that give them, then run this script again." >&2
            exit 1 ;;
    esac
    packages "$index" "$@"
    case "$FAMILY" in
        # -Syu: Arch supports no install without the system's update, and an old package list names files the mirrors no longer have
        arch) command="sudo pacman -Syu --needed ${PKGS[*]}" ;;
        debian) command="sudo apt update && sudo apt install ${PKGS[*]}" ;;
        fedora) command="sudo dnf install ${PKGS[*]}" ;;
        suse) command="sudo zypper install ${PKGS[*]}" ;;
    esac
    if [ "$CHECK" = 1 ]; then
        echo "$command"
        exit 0
    fi
    echo "Missing: $*" >&2
    echo "Install them with:" >&2
    echo "    $command" >&2
    echo "Then run this script again." >&2
    exit 1
}

# Makes the image SteamOS builds in, unless it's there: SteamOS's own packages, so the binary fits the host's glibc and libraries
IMAGE_NAME=localhost/melonade-desktop-build
make_image() {
    if ! command -v podman >/dev/null; then
        echo "SteamOS's root is read-only, so this script builds in a container there, and podman, which runs it, isn't on PATH." >&2
        exit 1
    fi
    packages 0 cmake ninja pkg-config cc c++ "${LIBS[@]}"
    # -yyuu also downgrades the base image's newer packages to SteamOS's; CheckSpace would warn about every man page the base image lacks
    local recipe="FROM docker.io/library/archlinux:base
RUN sed '/^DBPath/d; /^CheckSpace/d' /host/pacman.conf > /etc/pacman.conf \\
 && cp /host/mirrorlist /etc/pacman.d/mirrorlist && cp /host/keyrings/* /usr/share/pacman/keyrings/ \\
 && pacman-key --init && pacman-key --populate archlinux holo \\
 && pacman -Syyuu --noconfirm && pacman -S --noconfirm --needed ${PKGS[*]} \\
 && rm -rf /var/cache/pacman/pkg/*"
    # a SteamOS update or another recipe gives another tag, so a new image
    IMAGE="$IMAGE_NAME:$BUILD_ID-$(cksum <<< "$recipe" | cut -d ' ' -f 1)"
    podman image exists "$IMAGE" && return
    echo "making the build container's image for SteamOS $VERSION_ID (once per SteamOS version; it downloads the compiler and libraries)"
    # Ctrl-C isn't a failed build, so it skips the message
    trap 'exit 130' INT
    if ! podman build --no-cache --tag "$IMAGE" --volume /etc/pacman.conf:/host/pacman.conf:ro \
        --volume /etc/pacman.d/mirrorlist:/host/mirrorlist:ro --volume /usr/share/pacman/keyrings:/host/keyrings:ro - <<< "$recipe"
    then
        echo "The build container's image couldn't be made; podman's error is above. It needs the network and 2 GB of free disk." >&2
        echo "If a download broke off, running the same command again can help." >&2
        exit 1
    fi
    trap - INT
    # the images of other SteamOS versions go, by this script's tags only; one that's in use stays
    podman images --format '{{.Repository}}:{{.Tag}}' | { grep "^$IMAGE_NAME:" || true; } | { grep -v ":$BUILD_ID-" || true; } \
        | xargs -r podman rmi >/dev/null 2>&1 || true
}

# Warns when the image has newer libraries than the host: Valve's repos can move on before the host's next update
warn_newer() {
    local db newer
    db="$(sed -n 's/^DBPath *= *//p' /etc/pacman.conf)"
    packages 0 "${LIBS[@]}"
    # shellcheck disable=SC2016
    newer="$(podman run --rm --volume "${db:-/var/lib/pacman}:/host/db:ro" "$IMAGE" bash -c 'for pkg in "$@"; do
        image="$(pacman -Q "$pkg" | cut -d " " -f 2)"
        host="$(pacman -Q --dbpath /host/db "$pkg" | cut -d " " -f 2)"
        [ "$(vercmp "$image" "$host")" -le 0 ] || echo "    $pkg $image (this system has ${host:-none})"
    done' bash glibc gcc-libs glib2 "${PKGS[@]}")"
    if [ -n "$newer" ]; then
        echo "warning: the build container has newer libraries than this system, so the app may not start here; update SteamOS:" >&2
        echo "$newer" >&2
    fi
}

# Runs a command in the container, in the repo at its host path; the container's root is the user outside
in_container() {
    local tty=()
    # both, or podman swallows Ctrl-C
    [ -t 0 ] && [ -t 1 ] && tty=(--interactive --tty)
    podman run --rm --init "${tty[@]}" --volume "$PWD:$PWD" --workdir "$PWD" "$IMAGE" "$@"
}

# the submodules the desktop's CMake project uses: the core and the app's enet and mGBA
SUBMODULES=(melonDS-android-lib app/src/main/cpp/enet app/src/main/cpp/mgba)
init_submodules() {
    local path need=()
    for path in "${SUBMODULES[@]}"; do
        [ -f "$path/CMakeLists.txt" ] || need+=("$path")
    done
    if [ ${#need[@]} -gt 0 ]; then
        git submodule update --init "${need[@]}"
    fi
}

if [ "$WINDOWS" = 1 ]; then
    # Debian and Ubuntu can have two of each compiler, and their plain names may point at the win32 thread model's, which has no
    # std::condition_variable; so there the -posix ones are asked for by name (on Arch, Fedora and openSUSE the plain names are posix)
    MINGW_CC=x86_64-w64-mingw32-gcc
    MINGW_CXX=x86_64-w64-mingw32-g++
    if [ "$FAMILY" = debian ]; then
        MINGW_CC+=-posix
        MINGW_CXX+=-posix
    fi
    need=()
    for tool in cmake ninja "$MINGW_CC" "$MINGW_CXX" x86_64-w64-mingw32-windres; do
        command -v "$tool" >/dev/null || need+=("$tool")
    done
    # SDL2's official MinGW release, downloaded once and checked
    SDL_VERSION=2.32.10
    SDL_SHA256=83a5d74012311edc3c0d40ea6faecbe57ad692aa033fa5dc273cc937e3938ff2
    DEPS="$HOME/.cache/melonadeDS-deps"
    SDL_PREFIX="$DEPS/sdl2-mingw/SDL2-$SDL_VERSION/x86_64-w64-mingw32"
    if [ ! -f "$SDL_PREFIX/lib/cmake/SDL2/sdl2-config.cmake" ]; then
        command -v curl >/dev/null || need+=(curl)
    fi
    if [ ${#need[@]} -gt 0 ] && [ "${ID:-}" = steamos ]; then
        echo "--windows isn't supported on SteamOS: its root is read-only, and the build container has no MinGW-w64" >&2
        exit 1
    fi
    [ ${#need[@]} -eq 0 ] || missing "${need[@]}"

    if [ ! -f "$SDL_PREFIX/lib/cmake/SDL2/sdl2-config.cmake" ]; then
        archive="$DEPS/dl/SDL2-devel-$SDL_VERSION-mingw.tar.gz"
        mkdir -p "$DEPS/dl" "$DEPS/sdl2-mingw"
        curl -fL -o "$archive.part" "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/SDL2-devel-$SDL_VERSION-mingw.tar.gz"
        if ! echo "$SDL_SHA256  $archive.part" | sha256sum -c --quiet -; then
            echo "the SDL2 download's SHA-256 is wrong; it was not unpacked" >&2
            rm -f "$archive.part"
            exit 1
        fi
        mv "$archive.part" "$archive"
        tar -xzf "$archive" -C "$DEPS/sdl2-mingw"
    fi

    init_submodules
    BUILD=build-desktop-windows
    cmake -G Ninja -S desktop -B "$BUILD" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=x86_64 \
        -DCMAKE_C_COMPILER="$MINGW_CC" -DCMAKE_CXX_COMPILER="$MINGW_CXX" \
        -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres -DCMAKE_PREFIX_PATH="$SDL_PREFIX"
    cmake --build "$BUILD"
    echo "built $BUILD/melonade-desktop.exe, with SDL2.dll next to it"
    exit 0
fi

need=()
for tool in cmake ninja pkg-config; do
    command -v "$tool" >/dev/null || need+=("$tool")
done
CC_BIN="${CC:-cc}"
CXX_BIN="${CXX:-c++}"
# a compiler named by CC or CXX has no package here: say its name and stop
for var in CC CXX; do
    if [ -n "${!var:-}" ] && ! command -v "${!var}" >/dev/null; then
        echo "$var is ${!var}, which isn't installed or isn't on PATH" >&2
        exit 1
    fi
done
command -v "$CC_BIN" >/dev/null || need+=(cc)
command -v "$CXX_BIN" >/dev/null || need+=(c++)
# libsystemd: sd-bus for the desktop portal and the sleep signal; x11: the headers SDL_syswm.h includes (the file dialog's parent window); libdrm: the
# display's vblanks for frame pacing
LIBS=(sdl2 libcrypto egl glesv2 libcurl libsecret-1 fontconfig libwebp libwebpdemux libsystemd x11 libdrm)
if command -v pkg-config >/dev/null; then
    for lib in "${LIBS[@]}"; do
        pkg-config --exists "$lib" || need+=("$lib")
    done
else
    # no pkg-config to ask: name all the libraries (the package managers skip what's installed)
    need+=("${LIBS[@]}")
fi
if [ "$CHECK" = 1 ]; then
    [ ${#need[@]} -eq 0 ] || [ "${ID:-}" = steamos ] || missing "${need[@]}"
    exit 0
fi
# what runs the build's commands: nothing, or SteamOS's container (its compiler is new enough, so it skips the check below)
RUN=()
BUILD=build-desktop-linux
STAGE="$PWD/$BUILD/install-stage"
if [ ${#need[@]} -gt 0 ] && [ "${ID:-}" = steamos ]; then
    if [ -n "$INSTALL" ]; then
        if [[ "$(realpath -m "$INSTALL")/" == "$STAGE/"* ]]; then
            echo "$INSTALL is in the folder this script installs through and then deletes; give another PREFIX" >&2
            exit 1
        fi
        if ! mkdir -p "$INSTALL" || [ ! -w "$INSTALL" ]; then
            echo "$INSTALL can't be written to; SteamOS's root is read-only, so give a PREFIX in your home folder" >&2
            exit 1
        fi
        # -s keeps symlinks; CMake refuses a prefix that starts with //
        INSTALL="$(realpath -s "$INSTALL")"
    fi
    make_image
    warn_newer
    RUN=(in_container)
elif [ ${#need[@]} -gt 0 ]; then
    missing "${need[@]}"
fi

# The oldest compiler that builds the code is GCC 13. The desktop is C++20 and parses and prints doubles with std::from_chars and
# std::to_chars (src/lua/LuaText.cpp, LuaScriptOption.cpp), which libstdc++ has since 11; and app/src/main/cpp/RewindManager.h uses
# size_t with only <list>, <stdint.h> and <array> included, which declare it since libstdc++ 13. This compiles the same code.
if [ ${#RUN[@]} -eq 0 ] && ! printf '%s\n' '#include <list>' '#include <stdint.h>' '#include <array>' 'void f(size_t);' '#include <charconv>' '#include <set>' \
    'int main() { char b[32]; double v = 0; std::to_chars(b, b + 32, 1.5, std::chars_format::fixed, 3);' \
    'std::from_chars(b, b + 32, v); return std::set<int>{}.contains(1); }' \
    | "$CXX_BIN" -std=c++20 -x c++ -fsyntax-only - 2>/dev/null; then
    echo "$CXX_BIN ($("$CXX_BIN" --version | head -n 1)) can't build this C++20 code: it needs GCC 13 or newer (or Clang with libstdc++ 13)." >&2
    echo "Install a newer compiler and point CXX and CC at it, then run this script again." >&2
    exit 1
fi

init_submodules
"${RUN[@]}" cmake -G Ninja -S desktop -B "$BUILD" -DCMAKE_BUILD_TYPE=Release
if [ ${#RUN[@]} -gt 0 ]; then
    # packages keep their old file dates, so ninja can't see that another image's headers and libraries changed
    image_id="$(podman image inspect --format '{{.Id}}' "$IMAGE")"
    if [ "$(cat "$BUILD/container-image" 2>/dev/null)" != "$image_id" ]; then
        "${RUN[@]}" cmake --build "$BUILD" --target clean
        echo "$image_id" > "$BUILD/container-image"
    fi
fi
if [ "$TEST" = 1 ]; then
    "${RUN[@]}" cmake --build "$BUILD" --target all melonade-desktop-core-tests
    echo "built $BUILD/melonade-desktop"
    "$BUILD/melonade-desktop-tests"
    "$BUILD/melonade-desktop-core-tests"
else
    "${RUN[@]}" cmake --build "$BUILD" --target melonade-desktop
    echo "built $BUILD/melonade-desktop"
fi
if [ -n "$INSTALL" ]; then
    # only the app's own rules (the enet submodule has rules for its library and headers)
    if [ ${#RUN[@]} -gt 0 ]; then
        # the container installs into the build folder, and the copy to PREFIX, made here, follows any folder symlinks in it
        rm -rf "$STAGE"
        "${RUN[@]}" env DESTDIR="$STAGE" cmake --install "$BUILD" --component melonade --prefix "$INSTALL" >/dev/null
        (cd "$STAGE$INSTALL" && umask 022 && find . -type f -exec cp --parents --remove-destination -t "$INSTALL" {} +)
        rm -rf "$STAGE"
    else
        cmake --install "$BUILD" --component melonade --prefix "$INSTALL"
    fi
    echo "installed into $INSTALL: run $INSTALL/bin/melonade-desktop, or start melonadeDS from the menu"
fi
