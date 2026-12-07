{ pkgs ? import <nixpkgs> { } }:

# Reuse nixpkgs' pinned DXVK source. The checkout never contains the full
# upstream tree; only these two patches are part of this repository.
pkgs.dxvk.dxvk64.overrideAttrs (old: {
  patches = (old.patches or [ ]) ++ [
    ../patches/dxvk/0001-dxgi-output-duplication.patch
    ../patches/dxvk/0002-obs-preview-gamma.patch
  ];
})
