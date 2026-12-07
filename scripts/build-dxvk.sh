#!/usr/bin/env bash
set -euo pipefail

# Build the patched 64-bit DXVK used by Livehime without Nix.
#
# The upstream source is fetched into build/dxvk-src and is never committed.
# The tag and commit are pinned to the same DXVK release used by default.nix.

readonly DXVK_VERSION=3.1.1
readonly DXVK_TAG=v${DXVK_VERSION}
readonly DXVK_COMMIT=b1a1c99ab52b687cf950d62c88bc2fa316b41663

repo_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
dxvk_url=${DXVK_GIT_URL:-https://github.com/doitsujin/dxvk.git}
src=${DXVK_SRC:-$repo_root/build/dxvk-src}
out=${1:-$repo_root/build/dxvk}
build_dir=${DXVK_BUILD_DIR:-$repo_root/build/dxvk-build}
jobs=${JOBS:-$(nproc)}

usage() {
    echo "usage: $0 [output-directory]" >&2
    echo "example: $0 build/dxvk" >&2
    echo "env: DXVK_GIT_URL, DXVK_SRC, DXVK_BUILD_DIR, JOBS" >&2
}

die() {
    echo "error: $*" >&2
    exit 1
}

if [ "$#" -gt 1 ]; then
    usage
    exit 2
fi
case "${1:-}" in
    -h|--help)
        usage
        exit 0
        ;;
esac

for cmd in git meson ninja x86_64-w64-mingw32-gcc x86_64-w64-mingw32-g++ x86_64-w64-mingw32-windres; do
    command -v "$cmd" >/dev/null 2>&1 || die "missing command: $cmd"
done
if ! command -v glslang >/dev/null 2>&1 && ! command -v glslangValidator >/dev/null 2>&1; then
    die "missing glslang or glslangValidator"
fi

mkdir -p "$repo_root/build"
out=$(realpath -m -- "$out")
build_dir=$(realpath -m -- "$build_dir")
src=$(realpath -m -- "$src")

for path in "$out" "$build_dir" "$src"; do
    case "$path" in
        /|"$repo_root") die "refusing to use $path as a build path" ;;
    esac
done
if [ "$out" = "$src" ] || [ "$out" = "$build_dir" ] || [ "$src" = "$build_dir" ]; then
    die "output, source and build directories must be different"
fi

mkdir -p "$(dirname -- "$src")"
if [ ! -d "$src/.git" ]; then
    if [ -n "${DXVK_SRC:-}" ]; then
        die "DXVK_SRC is not a git checkout: $src"
    fi
    rm -rf "$src"
    echo "cloning DXVK $DXVK_TAG ..."
    git clone --recursive --branch "$DXVK_TAG" --depth 1 "$dxvk_url" "$src"
fi

actual=$(git -C "$src" rev-parse HEAD)
if [ "$actual" != "$DXVK_COMMIT" ]; then
    if [ -n "${DXVK_SRC:-}" ]; then
        die "DXVK_SRC is at $actual, expected $DXVK_COMMIT"
    fi
    echo "checking out pinned DXVK commit $DXVK_COMMIT ..."
    git -C "$src" fetch --depth 1 origin "$DXVK_COMMIT"
    git -C "$src" checkout --force "$DXVK_COMMIT"
fi

git -C "$src" submodule update --init --recursive --depth 1
if [ -z "${DXVK_SRC:-}" ]; then
    # A managed source tree is reset so repeated runs start from the same
    # upstream files. A user-supplied DXVK_SRC is left untouched.
    git -C "$src" reset --hard "$DXVK_COMMIT"
    git -C "$src" clean -fd
fi

for patch in "$repo_root"/patches/dxvk/*.patch; do
    if git -C "$src" apply --reverse --check "$patch" >/dev/null 2>&1; then
        echo "already applied: $(basename "$patch")"
    else
        git -C "$src" apply --check "$patch" || die "patch does not apply: $(basename "$patch")"
        git -C "$src" apply "$patch"
        echo "applied: $(basename "$patch")"
    fi
done

rm -rf "$build_dir" "$out"
meson setup "$build_dir" "$src" \
    --cross-file "$src/build-win64.txt" \
    --buildtype release \
    --prefix "$out" \
    --bindir bin \
    --strip
ninja -C "$build_dir" -j "$jobs" install

test -f "$out/bin/dxgi.dll" || die "build did not produce $out/bin/dxgi.dll"
echo "built: $out/bin/dxgi.dll"
