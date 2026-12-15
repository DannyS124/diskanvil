#!/bin/bash
# DiskAnvil's Windows installer (setup.exe), made from the folder build.sh puts together, with
# Inno Setup's compiler running under wine. Unlike the MSI, it has a Components page so the person
# chooses what to install (FFmpeg and language packs are optional) and can change it by re-running.
#   packaging/windows/inno.sh [work folder build.sh used]
# Needs wine. The Inno Setup compiler is installed once into its own wine prefix (downloaded if it
# isn't there yet); nothing touches the rest of the system.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
work=$(realpath -m "${1:-${DISKANVIL_WINDOWS_WORK:-$HOME/.cache/diskanvil-windows}}")
[[ -f $work/DiskAnvil/diskanvil.exe ]] || { echo "No $work/DiskAnvil: run build.sh first." >&2; exit 1; }
version=$(sed -n 's/^ *VERSION \([0-9.]*\)$/\1/p' "$root/CMakeLists.txt" | head -1)

command -v wine >/dev/null || { echo "wine is needed to run the Inno Setup compiler." >&2; exit 1; }
export WINEPREFIX=${DISKANVIL_INNO_PREFIX:-$HOME/.cache/diskanvil-inno/wine}
export WINEDEBUG=${WINEDEBUG:--all}
iscc=$WINEPREFIX/drive_c/InnoSetup/ISCC.exe

# Install the Inno Setup compiler the first time (silent, into this prefix only).
if [[ ! -f $iscc ]]; then
    echo "==> Installing the Inno Setup compiler into $WINEPREFIX (one time)"
    cache=$(dirname "$WINEPREFIX")
    mkdir -p "$cache"
    is=$cache/is.exe
    [[ -f $is ]] || curl -fSL -o "$is" \
        "https://github.com/jrsoftware/issrc/releases/download/is-6_7_4/innosetup-6.7.4.exe"
    wine "$is" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP- /DIR="C:\\InnoSetup"
fi
[[ -f $iscc ]] || { echo "Inno Setup compiler still not found at $iscc" >&2; exit 1; }

# Inno Setup runs under wine, so give it Windows-style paths (wine maps the filesystem to Z:).
src_win=$(wine winepath -w "$work/DiskAnvil" 2>/dev/null | tr -d '\r')
out_win=$(wine winepath -w "$work" 2>/dev/null | tr -d '\r')
icon_win=$(wine winepath -w "$root/data/windows/diskanvil.ico" 2>/dev/null | tr -d '\r')

wine "$iscc" \
    "/DVersion=$version" "/DSrc=$src_win" "/DOut=$out_win" "/DIcon=$icon_win" \
    "$(wine winepath -w "$root/packaging/windows/diskanvil.iss" 2>/dev/null | tr -d '\r')"

echo "==> $work/diskanvilsetup-$version.exe"
