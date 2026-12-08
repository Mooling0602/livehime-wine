{
  description = "Livehime Wine capture: PipeWire helper + DXVK output duplication";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems (system: f (import nixpkgs { inherit system; }));
    in {
      packages = forAllSystems (pkgs: {
        livehime-capture = import ./nix/livehime-capture.nix { inherit pkgs; };
        dxvk-livehime = import ./nix/dxvk-livehime.nix { inherit pkgs; };
        livehime-tests = import ./nix/livehime-tests.nix { inherit pkgs; };
        default = import ./nix/dxvk-livehime.nix { inherit pkgs; };
      });

      overlays.default = final: prev: {
        livehime-capture = import ./nix/livehime-capture.nix { pkgs = final; };
        dxvk-livehime = import ./nix/dxvk-livehime.nix { pkgs = final; };
      };
    };
}
