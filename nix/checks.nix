# INSTALL-06. `nix flake check` runs both.
{ pkgs, bloodql }:

let
  asked = builtins.toJSON {
    jsonrpc = "2.0";
    id = 1;
    method = "initialize";
    params = {
      protocolVersion = "2025-06-18";
      capabilities = { };
      clientInfo = {
        name = "t";
        version = "1";
      };
    };
  };
in
{
  # It says its version, finds every library and answers an agent.
  starts = pkgs.runCommand "bloodql-starts" { nativeBuildInputs = [ bloodql ]; } ''
    export HOME=$TMPDIR
    said="$(bloodql --version)"
    [ "$said" = "BloodQL ${bloodql.version}" ] || { echo "It says $said"; exit 1; }
    lost="$(ldd ${bloodql}/lib/bloodql/bloodql ${bloodql}/lib/bloodql/lib/*.so | grep 'not found' || true)"
    [ -z "$lost" ] || { echo "$lost"; exit 1; }
    answer="$(echo ${pkgs.lib.escapeShellArg asked} | timeout 10 bloodql mcp 2>&1 | head -1)"
    case "$answer" in *'"serverInfo"'*) ;; *) echo "An agent hears $answer"; exit 1 ;; esac
    touch $out
  '';

  # A whole NixOS with a screen that nobody sees.
  nixos = pkgs.testers.runNixOSTest {
    name = "bloodql-nixos";
    nodes.machine = {
      environment.systemPackages = [
        bloodql
        pkgs.imagemagick
        pkgs.xorg-server
      ];
      # There is no graphics card in there, so Mesa draws.
      hardware.graphics.enable = true;
      users.users.ana.isNormalUser = true;
      virtualisation.memorySize = 2048;
    };
    testScript = ''
      machine.wait_for_unit("multi-user.target")
      machine.succeed("su - ana -c 'bloodql --version' | grep -Fx 'BloodQL ${bloodql.version}'")
      machine.succeed("grep -Fx 'Exec=bloodql %u' /run/current-system/sw/share/applications/bloodql.desktop")
      machine.succeed("test -s /run/current-system/sw/share/icons/hicolor/512x512/apps/bloodql.png")

      machine.execute("Xvfb :77 -screen 0 1440x900x24 >/dev/null 2>&1 &")
      machine.wait_for_file("/tmp/.X11-unix/X77")
      machine.execute("su - ana -c 'DISPLAY=:77 BLOODQL_UPDATES=http://127.0.0.1:9 bloodql' >/tmp/said 2>&1 &")
      # The window is there when more than a plain background is on the screen.
      try:
          machine.wait_until_succeeds("test $(import -display :77 -window root png:- | identify -format %k -) -gt 50", timeout=60)
      finally:
          print(machine.succeed("cat /tmp/said"))
      machine.succeed("pgrep -u ana -f lib/bloodql/bloodql")
      machine.succeed("import -display :77 -window root /tmp/window.png")
      machine.copy_from_machine("/tmp/window.png")
    '';
  };
}
