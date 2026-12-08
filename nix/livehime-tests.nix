{ pkgs ? import <nixpkgs> { } }:

# Cross-compile the DXGI test programs, so the Wine-side checks can run on a
# machine without a local mingw-w64 toolchain.  The result mirrors the output
# of `make tests`: one .exe per tests/*.c.
pkgs.pkgsCross.mingw-msvcrt-x86_64.stdenv.mkDerivation {
  pname = "livehime-tests";
  version = "0.1.0";

  src = ../tests;

  dontConfigure = true;

  buildPhase = ''
    runHook preBuild

    for source in *.c; do
      "$CC" -O2 -Wall -o "''${source%.c}.exe" "$source" \
        -ld3d11 -ldxgi -ldxguid -lole32 -luuid
    done

    runHook postBuild
  '';

  installPhase = ''
    runHook preInstall

    install -d "$out/bin"
    install -m 644 ./*.exe "$out/bin/"

    runHook postInstall
  '';
}
