#!/usr/bin/env bash
set -euo pipefail

if [ "$#" -lt 2 ]; then
  echo "usage: $0 <dxvk-result-dir> <capture-result-dir>" >&2
  echo "example: $0 result-dxvk result-capture" >&2
  exit 2
fi

dxvk_root=$1
capture_root=$2
prefix=${WINEPREFIX:-$HOME/.wine}
system32="$prefix/drive_c/windows/system32"

test -f "$dxvk_root/bin/dxgi.dll" || { echo "missing $dxvk_root/bin/dxgi.dll" >&2; exit 1; }
test -x "$capture_root/bin/livehime-capture" || { echo "missing capture helper" >&2; exit 1; }
test -d "$system32" || { echo "not a Wine prefix: $prefix" >&2; exit 1; }

install -Dm755 "$capture_root/bin/livehime-capture" "$HOME/.local/bin/livehime-capture"

backup="$system32/.livehime-backup"
if [ ! -d "$backup" ]; then
  mkdir -p "$backup"
  for dll in dxgi.dll d3d11.dll d3d10core.dll d3d9.dll; do
    [ -f "$system32/$dll" ] && cp -a "$system32/$dll" "$backup/$dll"
  done
fi

for dll in dxgi.dll d3d11.dll d3d10core.dll d3d9.dll; do
  if [ -f "$dxvk_root/bin/$dll" ]; then
    install -Dm644 "$dxvk_root/bin/$dll" "$system32/$dll"
  fi
done

# The direct-DXVK implementation no longer loads the old Wine shim.
rm -f "$system32/lhd.dll" "$prefix/drive_c/windows/syswow64/lhd.dll"

if command -v wine >/dev/null 2>&1; then
  for dll in dxgi d3d11 d3d10core d3d9; do
    wine reg add 'HKCU\Software\Wine\DllOverrides' /v "$dll" /d native /f >/dev/null 2>&1 || true
  done
fi

echo "installed helper: $HOME/.local/bin/livehime-capture"
echo "installed DXVK into: $prefix"
echo "backup: $backup"
echo "start the helper before Livehime: livehime-capture"
