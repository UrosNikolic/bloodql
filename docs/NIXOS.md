# BloodQL on NixOS

Try it without installing anything.

```sh
nix run github:UrosNikolic/bloodql
```

## Add it to your system

Add BloodQL to the flake of your system, then run `sudo nixos-rebuild switch --flake .#my-computer` with the name of your computer.

```nix
{
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  inputs.bloodql.url = "github:UrosNikolic/bloodql";

  outputs = { nixpkgs, bloodql, ... }: {
    nixosConfigurations.my-computer = nixpkgs.lib.nixosSystem {
      modules = [
        ./configuration.nix
        { environment.systemPackages = [ bloodql.packages.x86_64-linux.default ]; }
      ];
    };
  };
}
```

With Home Manager, put the same package into `home.packages`. To install it for yourself only, without touching a configuration, use a profile.

```sh
nix profile add github:UrosNikolic/bloodql
```

## New versions

Nix brings them, so BloodQL does not update itself there.

| Installed with | Update |
| --- | --- |
| The flake of your system | `nix flake update bloodql`, then `nixos-rebuild switch` as above |
| A profile | `nix profile upgrade bloodql` |

## Good to know

- If Nix says that `nix-command` or `flakes` is disabled, add `nix.settings.experimental-features = [ "nix-command" "flakes" ];` to your configuration. For a single command, `nix --extra-experimental-features "nix-command flakes" run github:UrosNikolic/bloodql` does it.
- Saved passwords need a keyring. GNOME and KDE bring one. On anything else, add `services.gnome.gnome-keyring.enable = true;`.
- Backups use the tools of each database. Add `pkgs.postgresql` for PostgreSQL, `pkgs.mariadb.client` for MariaDB or `pkgs.mysql84` for MySQL.
- This is for NixOS. On another Linux with Nix, take [the install line or a package](../README.md), since programs from Nix do not find the graphics driver there.
