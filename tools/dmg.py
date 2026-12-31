"""Puts BloodQL.app into a disk image, with the folder for apps beside it. Runs on a Mac after bin/app.

The window of the image is arranged once by Finder. When Finder does not answer, the image is plain and still works.
"""
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = f"{ROOT}/build/release/BloodQL-macos-arm64.dmg"
LAYOUT = """
tell application "Finder"
    tell disk "BloodQL"
        open
        tell container window
            set current view to icon view
            set toolbar visible to false
            set statusbar visible to false
            set the bounds to {300, 200, 860, 580}
        end tell
        set options to the icon view options of container window
        set arrangement of options to not arranged
        set icon size of options to 112
        set text size of options to 13
        set position of item "BloodQL.app" of container window to {150, 165}
        set position of item "Applications" of container window to {410, 165}
        update without registering applications
        delay 1
        close
    end tell
end tell
"""


def run(*words, **more):
    return subprocess.run(words, check=True, capture_output=True, text=True, **more)


def main():
    app = f"{ROOT}/build/BloodQL.app"
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
        files, rough, at = f"{folder}/files", f"{folder}/rough.dmg", "/Volumes/BloodQL"
        os.makedirs(files)
        run("ditto", app, f"{files}/BloodQL.app")
        os.symlink("/Applications", f"{files}/Applications")
        shutil.copy(f"{app}/Contents/Resources/BloodQL.icns", f"{files}/.VolumeIcon.icns")
        if os.path.exists(at):
            sys.exit(f"{at} is in use. Eject it first.")
        run("hdiutil", "create", "-volname", "BloodQL", "-srcfolder", files, "-fs", "HFS+", "-format", "UDRW", "-ov", rough)
        run("hdiutil", "attach", rough, "-noautoopen", "-mountpoint", at)
        try:
            if shutil.which("SetFile"):
                run("SetFile", "-a", "C", at)
            try:
                run("osascript", "-", input=LAYOUT, timeout=60)
                print("Finder arranged the window")
            except (subprocess.CalledProcessError, subprocess.TimeoutExpired) as e:
                print("Finder did not arrange the window.", (getattr(e, "stderr", "") or "it took too long").strip())
            shutil.rmtree(f"{at}/.fseventsd", ignore_errors=True)
            run("sync")
        finally:
            # Something like the search of the Mac can still have the volume open. All of it is written by now, so in the end it goes by force.
            for n in range(8):
                gone = subprocess.run(["hdiutil", "detach", at] + (["-force"] if n > 4 else []), capture_output=True, text=True)
                if gone.returncode == 0:
                    break
                print("The volume could not be ejected.", gone.stderr.strip(), flush=True)
                subprocess.run(["sleep", "2"])
        # Right after the volume is gone the system can still hold on to the file for a moment.
        for left in range(5, -1, -1):
            if os.path.exists(OUT):
                os.remove(OUT)
            done = subprocess.run(["hdiutil", "convert", rough, "-format", "ULMO", "-o", OUT], capture_output=True, text=True)
            if done.returncode == 0:
                break
            print("The disk image could not be packed.", done.stderr.strip(), flush=True)
            if not left:
                sys.exit(1)
            subprocess.run(["sleep", "3"])
    print(f"Made build/release/{os.path.basename(OUT)}, {os.path.getsize(OUT) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
