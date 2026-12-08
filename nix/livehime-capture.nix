{ pkgs ? import <nixpkgs> { } }:

pkgs.stdenv.mkDerivation {
  pname = "livehime-capture";
  version = "0.1.0";

  src = ../src;

  nativeBuildInputs = [ pkgs.pkg-config ];
  buildInputs = [ pkgs.pipewire pkgs.pipewire.dev pkgs.glib pkgs.libx11 pkgs.xwayland-satellite ];

  buildPhase = ''
    runHook preBuild
    gcc -O2 -Wall -Wextra -o livehime-capture capture/livehime-capture.c \
      $(pkg-config --cflags --libs gio-2.0 libpipewire-0.3) -lm
    gcc -O2 -Wall -Wextra -o livehime-overlay-hide runtime/livehime-overlay-hide.c \
      $(pkg-config --cflags --libs x11)
    runHook postBuild
  '';

  installPhase = ''
    runHook preInstall
    install -Dm755 livehime-capture $out/bin/livehime-capture
    install -Dm755 livehime-overlay-hide $out/bin/livehime-overlay-hide
    install -Dm755 runtime/livehime-launch $out/bin/livehime-launch
    install -Dm755 runtime/livehime-helper $out/bin/livehime-helper
    ln -s ${pkgs.xwayland-satellite}/bin/xwayland-satellite $out/bin/xwayland-satellite
    runHook postInstall
  '';

  meta = with pkgs.lib; {
    description = "PipeWire capture helper for Livehime under Wine";
    license = licenses.mit;
    platforms = platforms.linux;
    mainProgram = "livehime-capture";
  };
}
