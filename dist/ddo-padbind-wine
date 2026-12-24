#!/bin/sh
# Start the Windows DDO client under Wine or Proton with this addon loaded.
# Usage: ddo-padbind-wine /path/to/game-folder [exe]
set -eu

game_dir=${1:-}
exe=${2:-}
if [ -z "$game_dir" ]; then
    echo "usage: ddo-padbind-wine /path/to/game-folder [DDO.exe or launcher]" >&2
    exit 1
fi
if [ ! -d "$game_dir" ]; then
    echo "game folder not found: $game_dir" >&2
    exit 1
fi

here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if [ ! -f "$game_dir/xinput1_3.dll" ] && [ -f "$here/xinput1_3.dll" ]; then
    cp "$here/xinput1_3.dll" "$game_dir/xinput1_3.dll"
fi
if [ ! -f "$game_dir/ddo_padbind.ini" ] && [ -f "$here/ddo_padbind.ini" ]; then
    cp "$here/ddo_padbind.ini" "$game_dir/ddo_padbind.ini"
fi
if [ ! -x "$game_dir/ddo-padbind" ] && [ -x "$here/ddo-padbind" ]; then
    cp "$here/ddo-padbind" "$game_dir/ddo-padbind"
fi

if [ -z "$exe" ]; then
    if [ -f "$game_dir/DDO.exe" ]; then
        exe=DDO.exe
    else
        echo "no DDO.exe in $game_dir; pass the executable name" >&2
        exit 1
    fi
fi

# Wine and Proton otherwise keep their built-in xinput1_3 and skip the addon.
case ",${WINEDLLOVERRIDES:-}," in
    *,xinput1_3=*) ;;
    *) WINEDLLOVERRIDES="xinput1_3=n,b${WINEDLLOVERRIDES:+,$WINEDLLOVERRIDES}" ;;
esac
export WINEDLLOVERRIDES

wine_bin=${WINE:-wine}
cd "$game_dir"
exec "$wine_bin" "$exe"
