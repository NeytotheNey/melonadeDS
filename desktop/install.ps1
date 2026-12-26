# Installs melonadeDS on Windows from nothing: asks before it downloads the tools the build needs (its own copy of MSYS2), gets the source
# from GitHub, then builds with build.sh and installs the portable app and a Start menu shortcut. Run it again to update. It works alone and piped:
#
#   irm https://raw.githubusercontent.com/NeytotheNey/melonadeDS/main/desktop/install.ps1 | iex
#
# MELONADE_REPO and MELONADE_BRANCH name another source, MELONADE_DIR another folder for the tools, the source and the build.

# Runs a script in this MSYS2's bash and returns the exit code; not with "&", which passes quotes differently in PowerShell 5.1 and 7
function Invoke-Msys([string]$script, [string[]]$values) {
    $info = New-Object System.Diagnostics.ProcessStartInfo "$Msys\usr\bin\bash.exe"
    $info.UseShellExecute = $false
    $info.EnvironmentVariables['MSYSTEM'] = 'MINGW64'
    $info.EnvironmentVariables['CHERE_INVOKING'] = '1'
    # settings of the person's own MSYS2 or Git Bash, and build.sh's
    foreach ($name in 'HOME', 'MSYS2_PATH_TYPE', 'MSYS2_ARG_CONV_EXCL', 'BUILD_DIR', 'BUILD_TYPE') { $info.EnvironmentVariables.Remove($name) }
    $quoted = @($script.Replace("`r", ''), 'bash') + $values |
        ForEach-Object { '"' + ($_ -replace '(\\*)"', '$1$1\"' -replace '(\\+)$', '$1$1') + '"' }
    $info.Arguments = "-l -c $quoted"
    $process = [System.Diagnostics.Process]::Start($info)
    $process.WaitForExit()
    $process.ExitCode
}

function Assert-FreeDisk([string]$what, [int]$gigabytes) {
    $free = (New-Object System.IO.DriveInfo ([IO.Path]::GetPathRoot($Base))).AvailableFreeSpace
    if ($free -lt $gigabytes * 1GB) { throw "$what need $gigabytes GB of free disk for $Base; it has $([math]::Floor($free / 1MB)) MB." }
}

function Install-MelonadeTools {
    $marker = "$Msys\melonade-installer"
    $isUnpacked = Test-Path -LiteralPath $Msys
    if ($isUnpacked) {
        if (-not (Test-Path -LiteralPath $marker)) { throw "$Msys exists, but this script didn't make it. Move it away, then run this script again." }
        # it names the packages once all of them are installed
        if ([IO.File]::ReadAllText($marker) -eq "$Packages $Sdl2") { return }
    }
    Assert-FreeDisk 'The tools, the source and the build' 2

    Write-Host @"
The build needs tools that aren't installed. This script downloads them (about 200 MB) and installs them in a folder of its own:

    what    MSYS2 with $($Packages -replace 'mingw-w64-x86_64-', '' -replace ' ', ', ') and SDL2 2.32.10
    from    $MsysUrl
            and MSYS2's package servers, https://mirror.msys2.org
    into    $Msys (about 1.2 GB)

An MSYS2 you already have isn't used or changed. The source and the build take about 300 MB more in $Base.
The app goes into $App.

"@
    $answer = ''
    try { $answer = Read-Host 'Download and install them now? [y/N]' }
    catch { throw 'There is no terminal to ask in. Run this script in a PowerShell window.' }
    if ($answer -notmatch '^\s*y(es)?\s*$') { throw 'Nothing was installed.' }

    if (-not $isUnpacked) {
        $unpack = "$Msys-unpack"
        $setup = "$unpack\msys2.exe"
        [void](New-Item -ItemType Directory -Force $unpack)
        Write-Host "downloading $MsysUrl"
        # PowerShell 5.1's progress bar makes the download many times slower
        $ProgressPreference = 'SilentlyContinue'
        try { Invoke-WebRequest -UseBasicParsing $MsysUrl -OutFile $setup }
        catch { throw "MSYS2 wasn't downloaded: $_`nCheck the network, then run this script again." }
        if ((Get-FileHash -LiteralPath $setup -Algorithm SHA256).Hash -ne $MsysSha256) {
            throw "The download of MSYS2 doesn't have the published checksum, so it wasn't used. Run this script again. The file is $setup"
        }
        Write-Host "unpacking it into $Msys"
        $process = Start-Process $setup -ArgumentList "-y -o`"$unpack`"" -NoNewWindow -PassThru -Wait
        if ($process.ExitCode -ne 0) { throw "MSYS2 couldn't be unpacked into $unpack." }
        [IO.File]::WriteAllText("$unpack\msys64\melonade-installer", '')
        [IO.File]::Delete($setup)
        Move-Item -LiteralPath "$unpack\msys64" $Msys
        [IO.Directory]::Delete($unpack)
    }

    # the first update ends MSYS2 when it replaces the runtime, so its result says nothing; the second one does the rest
    [void](Invoke-Msys $UpdateScript)
    if ((Invoke-Msys "$UpdateScript`n$PackagesScript" @($Sdl2, $Packages)) -ne 0) {
        throw "The tools weren't installed; pacman's error is above. Check the network, then run this script again."
    }
    [IO.File]::WriteAllText($marker, "$Packages $Sdl2")
}

function Install-MelonadeApp {
    $release = "$Source\build-desktop\release\melonadeDS"
    [void](New-Item -ItemType Directory -Force $App)
    [IO.File]::WriteAllText("$App\$AppMarker", "desktop/install.ps1 made this folder and updates the program in it.`r`n")
    # before the exe, and not in an update: once the person removes portable.txt, the settings are in %APPDATA%
    if (-not (Test-Path -LiteralPath "$App\melonade-desktop.exe")) { Copy-Item -LiteralPath "$release\portable.txt" $App }
    Get-ChildItem -LiteralPath $release | Where-Object { $_.Name -ne 'portable.txt' } |
        ForEach-Object { Copy-Item -LiteralPath $_.FullName $App -Recurse -Force }

    $shortcut = "$env:APPDATA\Microsoft\Windows\Start Menu\Programs\melonadeDS.lnk"
    if (Test-Path -LiteralPath $shortcut) { return }
    try {
        $link = (New-Object -ComObject WScript.Shell).CreateShortcut($shortcut)
        $link.TargetPath = "$App\melonade-desktop.exe"
        $link.WorkingDirectory = $App
        $link.Save()
    } catch {
        # it can't take letters outside Windows' ANSI code page
        Write-Host "The Start menu shortcut couldn't be made. Start the app with $App\melonade-desktop.exe"
    }
}

function Install-Melonade {
    $ErrorActionPreference = 'Stop'
    $Repo = if ($env:MELONADE_REPO) { $env:MELONADE_REPO } else { 'https://github.com/NeytotheNey/melonadeDS.git' }
    $Branch = if ($env:MELONADE_BRANCH) { $env:MELONADE_BRANCH } else { 'main' }
    $Base = if ($env:MELONADE_DIR) { $env:MELONADE_DIR.TrimEnd('\') } else { "$env:LOCALAPPDATA\melonadeDS-build" }
    $Msys = "$Base\msys64"
    $Source = "$Base\source"
    $App = "$env:LOCALAPPDATA\Programs\melonadeDS"
    $AppMarker = 'installed-by-script.txt'
    $MsysUrl = 'https://github.com/msys2/msys2-installer/releases/download/2026-12-16/msys2-base-x86_64-20261216.sfx.exe'
    # published next to it, as .sha256
    $MsysSha256 = 'a05733f07e50a41649316ed7d850f50ecaf1750b2a1bfba3fd31f9d9dfe41024'
    $Packages = 'git mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja'
    # SDL2 itself, not sdl2-compat (README.md, Building)
    $Sdl2 = 'https://mirror.msys2.org/mingw/mingw64/mingw-w64-x86_64-SDL2-2.32.10-1-any.pkg.tar.zst'

    # only this script uses this MSYS2, so a lock is left from an interrupted run; pacman checks the packages' signatures
    $UpdateScript = @'
set -euo pipefail
exec </dev/null
# the key agent would keep the folder in use
trap 'gpgconf --homedir /etc/pacman.d/gnupg --kill all' EXIT
# MSYS2's first start does this too, but not again after an interruption
pacman-key --init
pacman-key --populate msys2
rm -f /var/lib/pacman/db.lck
pacman -Syuu --noconfirm --overwrite '*' --ignore mingw-w64-x86_64-SDL2
'@
    $PackagesScript = @'
pacman -S --needed --noconfirm --overwrite '*' $2
pacman -U --needed --noconfirm --overwrite '*' "$1"
'@
    # the same rules as in install.sh
    $SourceScript = @'
set -euo pipefail
exec </dev/null
REPO="$1" BRANCH="$2" SOURCE="$(cygpath -u "$3")"
SUBMODULES=(melonDS-android-lib app/src/main/cpp/enet app/src/main/cpp/mgba)
# in the main repo and each submodule: the commit this script checked out last
REF=refs/melonade/installed

stop() {
    printf '%s\n' "$@" >&2
    exit 1
}

# Stops when the source folder isn't this script's, or has changes or commits this script didn't make
check_source() {
    local dir commit
    [ "$(git config --file "$SOURCE/.git/config" melonade.installer 2>/dev/null)" = true ] \
        || stop "$1 exists, but this script didn't make it. Move it away, then run this script again."
    for dir in . "${SUBMODULES[@]}"; do
        # none: its download didn't finish
        commit="$(git -C "$SOURCE/$dir" rev-parse -q --verify "$REF" 2>/dev/null)" || continue
        if [ "$(git -C "$SOURCE/$dir" rev-parse HEAD)" != "$commit" ] \
            || [ -n "$(git -C "$SOURCE/$dir" status --porcelain --ignore-submodules=all)" ]; then
            stop "$(cygpath -wa "$SOURCE/$dir") has local changes, or an update was interrupted there, so it wasn't updated." \
                "Move $1 away to keep them, or delete it, then run this script again."
        fi
    done
}

failed="The source wasn't downloaded; git's error is above. Check the network, then run this script again."
if [ -e "$SOURCE" ]; then
    check_source "$3"
else
    git init -q "$SOURCE"
    git -C "$SOURCE" config melonade.installer true
    # over the person's own setting: git's recursion would move the submodules before their commits are there
    git -C "$SOURCE" config submodule.recurse false
fi
echo "getting the source ($BRANCH of $REPO) into $3"
# a repo that isn't there is an error, not a question for a login
export GIT_TERMINAL_PROMPT=0
git -C "$SOURCE" fetch --depth 1 "$REPO" "$BRANCH" || stop "$failed"
git -C "$SOURCE" checkout -q --detach FETCH_HEAD \
    || stop "The source couldn't be unpacked; git's error is above. Delete $3, then run this script again."
git -C "$SOURCE" update-ref "$REF" HEAD
for path in "${SUBMODULES[@]}"; do
    # --force: finishes a checkout that was interrupted (check_source has stopped for a person's changes)
    git -C "$SOURCE" submodule update --init --force --depth 1 "$path" || stop "$failed"
    git -C "$SOURCE/$path" update-ref "$REF" HEAD
done
'@
    $BuildScript = @'
set -o pipefail
cd "$1" && mkdir -p build-desktop || exit 1
# windres can't start gcc from its own folder when that path has a space, so it gets its own default command with gcc from PATH
export RCFLAGS="--preprocessor=gcc --preprocessor-arg=-E --preprocessor-arg=-xc-header --preprocessor-arg=-DRC_INVOKED"
MINGW=/mingw64 sh desktop/build.sh 2>&1 </dev/null | tee build-desktop/install.log
'@

    try {
        if (-not [Environment]::Is64BitOperatingSystem) { throw 'melonadeDS needs a 64-bit Windows.' }
        # gcc's linker can't open files in a folder with other letters
        if ($Base -notmatch '^[A-Za-z]:(\\[A-Za-z0-9 ._-]+)+$') {
            throw "The build tools don't work in $Base. The path may only have the letters A to Z, digits, spaces and . _ -`n" +
                "Choose another folder for them, then run this script again in the same window, for example:`n    `$env:MELONADE_DIR = 'C:\melonadeDS-build'"
        }
        if (Get-Process melonade-desktop -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq "$App\melonade-desktop.exe" }) {
            throw 'melonadeDS is running. Close it, then run this script again.'
        }
        if ((Test-Path -LiteralPath $App) -and -not (Test-Path -LiteralPath "$App\$AppMarker")) {
            throw "$App exists, but this script didn't make it. Move it away, then run this script again."
        }
        Assert-FreeDisk 'The source and the build' 1

        Install-MelonadeTools
        if ((Invoke-Msys $SourceScript @($Repo, $Branch, $Source)) -ne 0) { throw "melonadeDS wasn't installed." }
        if ((Invoke-Msys $BuildScript @($Source)) -ne 0) { throw "The build failed. Its log is $Source\build-desktop\install.log" }
        Install-MelonadeApp
        Write-Host "installed melonadeDS into $App. Run this script again to update it; that keeps its settings."
    } catch {
        Write-Host $_ -ForegroundColor Red
        # typed as the one-liner, "exit" would close the person's window
        if ($PSCommandPath) { exit 1 }
    }
}

# the last line, so an interrupted download runs nothing
Install-Melonade
