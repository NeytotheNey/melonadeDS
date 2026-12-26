#!/usr/bin/env bash
# Installs melonade-desktop on Linux from nothing: gets the source from GitHub into ~/.local/src/melonadeDS, asks before it installs the
# packages the build needs, then builds and installs into ~/.local with build-linux.sh. Run it again to update. It works alone and piped:
#
#   curl -fsSL https://raw.githubusercontent.com/NeytotheNey/melonadeDS/main/desktop/install.sh | bash
#
# MELONADE_REPO and MELONADE_BRANCH name another source.
set -euo pipefail

REPO="${MELONADE_REPO:-https://github.com/NeytotheNey/melonadeDS.git}"
BRANCH="${MELONADE_BRANCH:-main}"
SOURCE="$HOME/.local/src/melonadeDS"
# as in build-linux.sh, which has no source to update yet
SUBMODULES=(melonDS-android-lib app/src/main/cpp/enet app/src/main/cpp/mgba)
# in the main repo and each submodule: the commit this script checked out last
REF=refs/melonade/installed

stop() {
    printf '%s\n' "$@" >&2
    exit 1
}

# Shows a command that uses sudo and runs it after a yes from the terminal (stdin may be the pipe this script comes from)
ask_and_run() {
    local answer=""
    printf '%s\n' "The build needs packages that aren't installed. This command installs them:" "" "    $1" ""
    command -v sudo >/dev/null || stop "sudo isn't installed. Run the command as root without sudo, then run this script again."
    (: </dev/tty) 2>/dev/null || stop "There is no terminal to ask in. Run the command yourself, then run this script again."
    read -r -p "Run it now? [y/N] " answer </dev/tty || true
    case "$answer" in
        [yY]|[yY][eE][sS]) ;;
        *) stop "Nothing was installed. Run this command yourself, then run this script again:" "    $1" ;;
    esac
    bash -c "$1" </dev/tty || stop "The packages weren't installed; the error is above. The command was:" "    $1"
}

install_git() {
    # pacman last: Debian and Ubuntu have a game with that name
    if command -v apt >/dev/null; then ask_and_run "sudo apt update && sudo apt install git"
    elif command -v dnf >/dev/null; then ask_and_run "sudo dnf install git"
    elif command -v zypper >/dev/null; then ask_and_run "sudo zypper install git"
    elif command -v pacman >/dev/null; then ask_and_run "sudo pacman -Syu --needed git"
    else stop "This script doesn't know this distro's package manager. Install git, then run it again."
    fi
}

# Stops when the source folder isn't this script's, or has changes or commits this script didn't make
check_source() {
    local dir commit
    [ "$(git config --file "$SOURCE/.git/config" melonade.installer 2>/dev/null)" = true ] \
        || stop "$SOURCE exists, but this script didn't make it. Move it away, then run this script again."
    for dir in . "${SUBMODULES[@]}"; do
        # none: its download didn't finish
        commit="$(git -C "$SOURCE/$dir" rev-parse -q --verify "$REF" 2>/dev/null)" || continue
        if [ "$(git -C "$SOURCE/$dir" rev-parse HEAD)" != "$commit" ] \
            || [ -n "$(git -C "$SOURCE/$dir" status --porcelain --ignore-submodules=all)" ]; then
            stop "$(realpath "$SOURCE/$dir") has local changes, or an update was interrupted there, so it wasn't updated." \
                "Move $SOURCE away to keep them, or delete it, then run this script again."
        fi
    done
}

get_source() {
    local path
    local failed="The source wasn't downloaded; git's error is above. Check the network, then run this script again."
    if [ -e "$SOURCE" ]; then
        check_source
    else
        git init -q "$SOURCE"
        git -C "$SOURCE" config melonade.installer true
        # over the person's own setting: git's recursion would move the submodules before their commits are there
        git -C "$SOURCE" config submodule.recurse false
    fi
    echo "getting the source ($BRANCH of $REPO) into $SOURCE"
    # a repo that isn't there is an error, not a question for a login
    export GIT_TERMINAL_PROMPT=0
    git -C "$SOURCE" fetch --depth 1 "$REPO" "$BRANCH" || stop "$failed"
    git -C "$SOURCE" checkout -q --detach FETCH_HEAD \
        || stop "The source couldn't be unpacked; git's error is above. Delete $SOURCE, then run this script again."
    git -C "$SOURCE" update-ref "$REF" HEAD
    for path in "${SUBMODULES[@]}"; do
        # --force: finishes a checkout that was interrupted (check_source has stopped for a person's changes)
        git -C "$SOURCE" submodule update --init --force --depth 1 "$path" || stop "$failed"
        git -C "$SOURCE/$path" update-ref "$REF" HEAD
    done
}

main() {
    local free command log
    [ "$EUID" -ne 0 ] || stop "Run this script as your own user, not as root: it installs into your home folder."
    free="$(df -k --output=avail "$HOME" | tail -n 1)"
    [ "$free" -ge 1048576 ] || stop "The source and the build need 1 GB of free disk in $HOME; it has $((free / 1024)) MB."

    command -v git >/dev/null || install_git
    get_source

    command="$("$SOURCE/desktop/build-linux.sh" --check)" || exit 1
    [ -z "$command" ] || ask_and_run "$command"

    log="$SOURCE/build-desktop-linux/install.log"
    mkdir -p "${log%/*}"
    # Ctrl-C isn't a failed build
    trap 'exit 130' INT
    "$SOURCE/desktop/build-linux.sh" --install 2>&1 </dev/null | tee "$log" || stop "The build failed. Its log is $log"
}

# the last line, so an interrupted download runs nothing
main
