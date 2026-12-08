{ pkgs ? import <nixpkgs> { } }:

{
  livehime-capture = import ./nix/livehime-capture.nix { inherit pkgs; };
  dxvk-livehime = import ./nix/dxvk-livehime.nix { inherit pkgs; };
  livehime-tests = import ./nix/livehime-tests.nix { inherit pkgs; };
}
