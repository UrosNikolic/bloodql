"""Opens the disk image, copies the app out of it like a person does, and uses that copy. Runs on a Mac."""
import os
import subprocess
import sys
import tempfile

import systems

DMG = f"{systems.OUT}/BloodQL-macos-arm64.dmg"
failed = 0


def check(title, good, about=""):
    global failed
    failed += not good
    print(f"INSTALL-03 {'pass' if good else 'FAIL'} {title}{'' if good else f': {about}'}", flush=True)


def said(*words):
    done = subprocess.run(words, capture_output=True, text=True, timeout=60)
    return done.returncode, (done.stdout + done.stderr).strip()


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
        at = "/Volumes/BloodQL"
        code, why = said("hdiutil", "attach", DMG, "-readonly", "-noautoopen", "-mountpoint", at)
        check("The image opens", code == 0, why)
        try:
            inside = sorted(n for n in os.listdir(at) if not n.startswith("."))
            check("It shows the app and the folder for apps", inside == ["Applications", "BloodQL.app"] and os.readlink(f"{at}/Applications") == "/Applications", inside)
            check("Finder remembers where they stand", os.path.exists(f"{at}/.DS_Store"), os.listdir(at))
            os.makedirs(f"{systems.ROOT}/build/pictures", exist_ok=True)
            said("open", at)
            said("sleep", "3")
            said("screencapture", "-x", f"{systems.ROOT}/build/pictures/dmg.png")
            code, why = said("ditto", f"{at}/BloodQL.app", f"{folder}/BloodQL.app")
            check("The app can be copied out", code == 0, why)
        finally:
            said("osascript", "-e", 'tell application "Finder" to close every window')
            code, why = said("hdiutil", "detach", at)
        check("The image goes away again", code == 0, why)
        app = f"{folder}/BloodQL.app"
        code, why = said("codesign", "--verify", "--deep", "--strict", app)
        check("The copy is whole", code == 0, why)
        code, why = said(f"{app}/Contents/MacOS/BloodQL", "--version")
        check("It runs and says its version", why == f"BloodQL {systems.version()}", why)
        with open(f"{app}/Contents/Resources/package.txt") as f:
            check("It keeps itself up to date", f.read().strip() == "folder")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
