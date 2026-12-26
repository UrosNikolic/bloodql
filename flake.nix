{
  description = "BloodQL, the fastest open source database GUI";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      # The only Linux that BloodQL is built for.
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
      bloodql = pkgs.callPackage ./nix/package.nix { };
    in
    {
      packages.${system} = {
        inherit bloodql;
        default = bloodql;
      };
      overlays.default = final: _: { bloodql = final.callPackage ./nix/package.nix { }; };
      checks.${system} = import ./nix/checks.nix { inherit pkgs bloodql; };
      formatter.${system} = pkgs.nixfmt;
    };
}
