#!/usr/bin/env bash
set -euo pipefail

if [ "$#" -ne 2 ]; then
  echo "usage: $0 <dxvk-result-dir> <capture-result-dir>" >&2
  echo "example: $0 build/dxvk build/capture" >&2
  exit 2
fi

dxvk_root=$1
capture_root=$2
script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
prefix=${WINEPREFIX:-$HOME/.wine}
bindir=${LIVEHIME_BIN_DIR:-$HOME/.local/bin}
system32="$prefix/drive_c/windows/system32"
wine=${WINE_BIN:-wine}

if [ -f "$dxvk_root/bin/dxgi.dll" ]; then
  dxvk_bin=$dxvk_root/bin
elif [ -f "$dxvk_root/x64/dxgi.dll" ]; then
  dxvk_bin=$dxvk_root/x64
else
  echo "missing $dxvk_root/bin/dxgi.dll or $dxvk_root/x64/dxgi.dll" >&2
  exit 1
fi
test -x "$capture_root/bin/livehime-capture" || { echo "missing $capture_root/bin/livehime-capture" >&2; exit 1; }
test -x "$capture_root/bin/livehime-overlay-hide" || { echo "missing $capture_root/bin/livehime-overlay-hide" >&2; exit 1; }
test -x "$capture_root/bin/livehime-launch" || { echo "missing $capture_root/bin/livehime-launch" >&2; exit 1; }
test -x "$capture_root/bin/livehime-helper" || { echo "missing $capture_root/bin/livehime-helper" >&2; exit 1; }
test -d "$system32" || { echo "not a Wine prefix: $prefix" >&2; exit 1; }

install_if_changed() {
  local src=$1 dest=$2 mode=$3
  if [ -f "$dest" ] && cmp -s "$src" "$dest"; then
    if [ "$mode" != 755 ] || [ -x "$dest" ]; then
      return 0
    fi
  fi
  install -Dm"$mode" "$src" "$dest"
}

install_if_changed "$capture_root/bin/livehime-capture" "$bindir/livehime-capture" 755
install_if_changed "$capture_root/bin/livehime-overlay-hide" "$bindir/livehime-overlay-hide" 755
install_if_changed "$capture_root/bin/livehime-launch" "$bindir/livehime-launch" 755
install_if_changed "$capture_root/bin/livehime-helper" "$bindir/livehime-helper" 755
if [ -x "$capture_root/bin/xwayland-satellite" ]; then
  install_if_changed "$capture_root/bin/xwayland-satellite" "$bindir/xwayland-satellite" 755
fi

backup="$system32/.livehime-backup"
if [ ! -d "$backup" ]; then
  mkdir -p "$backup"
fi
for dll in dxgi.dll d3d11.dll d3d10core.dll d3d9.dll; do
  if [ -f "$system32/$dll" ] && [ ! -f "$backup/$dll" ]; then
    cp -a "$system32/$dll" "$backup/$dll"
  fi
done

for dll in dxgi.dll d3d11.dll d3d10core.dll d3d9.dll; do
  if [ -f "$dxvk_bin/$dll" ]; then
    install_if_changed "$dxvk_bin/$dll" "$system32/$dll" 644
  fi
done

# The direct-DXVK implementation no longer loads the old Wine shim.
rm -f "$system32/lhd.dll" "$prefix/drive_c/windows/syswow64/lhd.dll"

if command -v "$wine" >/dev/null 2>&1; then
  for dll in dxgi d3d11 d3d10core d3d9; do
    WINEPREFIX="$prefix" "$wine" reg add 'HKCU\Software\Wine\DllOverrides' /v "$dll" /d native /f >/dev/null 2>&1 || true
  done
else
  echo "warning: $wine not found; set the DllOverrides to native with winecfg" >&2
fi

if [ "${LIVEHIME_SKIP_DESKTOP:-0}" != "1" ]; then
  "$script_dir/livehime-desktop.sh" install --launcher "$bindir/livehime-launch" --prefix "$prefix"
else
  echo "skipped desktop entry generation (LIVEHIME_SKIP_DESKTOP=1)" >&2
fi

echo "installed helper: $bindir/livehime-capture"
echo "installed overlay watcher: $bindir/livehime-overlay-hide"
echo "installed launcher: $bindir/livehime-launch"
echo "installed control command: $bindir/livehime-helper"
case ":$PATH:" in
  *":$bindir:"*) ;;
  *) echo "warning: $bindir is not on PATH; add it so livehime-helper can be run by name" >&2 ;;
esac
echo "installed DXVK into: $prefix"
echo "backup: $backup"
echo "start '哔哩哔哩直播姬（PipeWire 显示器捕获）' from the menu; the launcher starts the helper"
