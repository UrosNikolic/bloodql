"""Starts the AppImage the way people do, on a screen that nobody sees. Needs Xvfb, a Vulkan driver and ImageMagick."""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time

import systems

FILE = f"{systems.OUT}/{systems.NAMES['appimage']}"
PICTURES = f"{systems.ROOT}/build/pictures"
failed = 0


def check(title, good, about=""):
    global failed
    failed += not good
    print(f"INSTALL-02 {'pass' if good else 'FAIL'} {title}{'' if good else f': {about}'}", flush=True)


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
        # A name with a space, as in a folder of downloads.
        file, home = f"{folder}/My Apps/BloodQL.AppImage", f"{folder}/home"
        os.makedirs(os.path.dirname(file))
        os.makedirs(home)
        shutil.copy2(FILE, file)
        env = dict(os.environ, HOME=home, BLOODQL_UPDATES="http://127.0.0.1:9", BLOODQL_HOME=f"{home}/bloodql")
        env.pop("WAYLAND_DISPLAY", None)
        said = subprocess.run([file, "--version"], env=env, capture_output=True, text=True, timeout=30)
        check("It says its version", said.stdout.strip() == f"BloodQL {systems.version()}", said.stdout + said.stderr)

        # What an agent is told to start must still be there when the app has ended.
        lines = [{"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "t", "version": "1"}}}]
        heard = subprocess.run([file, "mcp"], env=env, input="".join(json.dumps(one) + "\n" for one in lines), capture_output=True, text=True, timeout=30)
        check("An agent can talk to it", '"serverInfo"' in heard.stdout, heard.stdout + heard.stderr)

        screen = subprocess.Popen(["Xvfb", ":77", "-screen", "0", "1440x900x24"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1.5)
        env["DISPLAY"] = ":77"
        run = subprocess.Popen([file], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        time.sleep(8)
        check("Its window stays open", run.poll() is None, run.stdout.read().decode()[-800:] if run.poll() is not None else "")
        os.makedirs(PICTURES, exist_ok=True)
        subprocess.run(["import", "-display", ":77", "-window", "root", f"{PICTURES}/appimage.png"], check=False)
        shades = subprocess.run(["identify", "-format", "%k", f"{PICTURES}/appimage.png"], capture_output=True, text=True).stdout
        check("And there is something on it", shades.isdigit() and int(shades) > 50, f"{shades} colours")
        run.terminate()
        try:
            run.wait(5)
        except subprocess.TimeoutExpired:
            run.kill()
        screen.terminate()
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
