#!/usr/bin/env bash
set -euo pipefail

prefix=${WINEPREFIX:-$HOME/.wine}
bindir=${LIVEHIME_BIN_DIR:-$HOME/.local/bin}
system32="$prefix/drive_c/windows/system32"
backup="$system32/.livehime-backup"
wine=${WINE_BIN:-wine}
script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)

if [ -x "$script_dir/livehime-desktop.sh" ]; then
    "$script_dir/livehime-desktop.sh" uninstall --prefix "$prefix" || true
fi

rm -f "$bindir/livehime-launch"
echo "removed launcher: $bindir/livehime-launch"

rm -f "$bindir/livehime-capture"
echo "removed helper: $bindir/livehime-capture"

if [ ! -d "$backup" ]; then
    echo "warning: $backup not found; leaving Wine DLLs and DllOverrides untouched" >&2
    echo "restore them manually with wineboot -u and winecfg if needed" >&2
    exit 0
fi

for dll in dxgi.dll d3d11.dll d3d10core.dll d3d9.dll; do
    if [ -f "$backup/$dll" ]; then
        install -Dm644 "$backup/$dll" "$system32/$dll"
        echo "restored: $dll"
    else
        rm -f "$system32/$dll"
        echo "removed installed file: $dll"
    fi
done
rm -rf "$backup"

if command -v "$wine" >/dev/null 2>&1; then
    for dll in dxgi d3d11 d3d10core d3d9; do
        WINEPREFIX="$prefix" "$wine" reg delete 'HKCU\Software\Wine\DllOverrides' /v "$dll" /f >/dev/null 2>&1 || true
    done
    echo "removed DXVK DllOverrides for: dxgi d3d11 d3d10core d3d9"
else
    echo "warning: $wine not found; remove the DllOverrides with winecfg" >&2
fi

echo "uninstalled from: $prefix"
