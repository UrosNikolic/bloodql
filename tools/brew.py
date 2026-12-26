"""Writes the recipe for Homebrew, and with --test installs it on this Mac from a list of its own and takes it away again.
With --tap FOLDER it brings the version that is out right now into a checkout of homebrew-tap and pushes it.

A formula and not a cask, because Homebrew keeps the files of a formula free of the mark that makes a Mac block apps without
Apple's signature. Nothing has to be switched off for that.
"""
import hashlib
import os
import subprocess
import sys
import urllib.request

import systems

FILE = f"{systems.OUT}/BloodQL-macos-arm64.zip"
TAP = "bloodql/trial"
failed = 0


def recipe(address, good, version):
    # A description may not begin with an article there.
    about = systems.ABOUT.removeprefix("The ")
    return f'''class Bloodql < Formula
  desc "{about[0].upper() + about[1:]}"
  homepage "{systems.SITE}"
  url "{address}"
  version "{version}"
  sha256 "{good}"
  license "MIT"

  livecheck do
    url "{systems.SITE}/releases/latest.json"
    regex(/"version":\\s*"([^"]+)"/i)
  end

  depends_on arch: :arm64
  depends_on :macos

  on_macos do
    depends_on macos: :sequoia
  end

  def install
    # Homebrew steps into the only folder of an archive, which is the app itself.
    app = prefix/"BloodQL.app"
    app.install Dir["*"]
    # This word tells the app that Homebrew brings new versions. The seal of the app has to follow.
    (app/"Contents/Resources/package.txt").atomic_write "manager\\n"
    system "codesign", "--force", "--deep", "--sign", "-", app
    (bin/"bloodql").write <<~SH
      #!/bin/sh
      if [ $# = 0 ]; then exec open "#{{opt_prefix}}/BloodQL.app"; fi
      exec "#{{opt_prefix}}/BloodQL.app/Contents/MacOS/BloodQL" "$@"
    SH
  end

  def caveats
    <<~TEXT
      Type bloodql to open it. This puts it into Applications as well
        ln -sfn #{{opt_prefix}}/BloodQL.app /Applications/BloodQL.app
    TEXT
  end

  test do
    assert_match version.to_s, shell_output("#{{bin}}/bloodql --version")
  end
end
'''


def check(title, good, about=""):
    global failed
    failed += not good
    print(f"INSTALL-05 {'pass' if good else 'FAIL'} {title}{'' if good else f': {about}'}", flush=True)


def brew(*words):
    done = subprocess.run(["brew", *words], capture_output=True, text=True, env=dict(os.environ, HOMEBREW_NO_AUTO_UPDATE="1", HOMEBREW_NO_INSTALL_CLEANUP="1", HOMEBREW_NO_ENV_HINTS="1"))
    return done.returncode, (done.stdout + done.stderr).strip()


def bring(folder):
    """What the website serves decides, so a version that was called back leaves Homebrew the same way."""
    asked = urllib.request.Request(f"{systems.SITE}/releases/latest.txt", headers={"User-Agent": "bloodql-release"})
    with urllib.request.urlopen(asked, timeout=20) as answer:
        lines = [line.split() for line in answer.read().decode().splitlines()]
    _, _, version, path, _, good = next(line for line in lines if line[:2] == ["macos", "arm64"])

    def git(*words):
        return subprocess.run(["git", "-C", folder, *words], check=True, capture_output=True, text=True).stdout.strip()

    git("pull", "--ff-only", "-q")
    systems.write(f"{folder}/Formula/bloodql.rb", recipe(systems.SITE + path, good, version))
    if not git("status", "--porcelain", "Formula/bloodql.rb"):
        print(f"Homebrew has {version} already")
        return 0
    git("add", "Formula/bloodql.rb")
    git("commit", "-qm", f"BloodQL {version}")
    git("push", "-q")
    print(f"Homebrew has {version} now")
    return 0


def main():
    if "--tap" in sys.argv:
        return bring(os.path.expanduser(sys.argv[sys.argv.index("--tap") + 1]))
    version = systems.version()
    with open(FILE, "rb") as f:
        good = hashlib.sha256(f.read()).hexdigest()
    path = f"{systems.OUT}/homebrew/bloodql.rb"
    systems.write(path, recipe(f"{systems.SITE}/releases/{version}/BloodQL-macos-arm64.zip", good, version))
    print("Made build/release/homebrew/bloodql.rb")
    if "--test" not in sys.argv:
        return 0
    code, why = brew("tap-new", "--no-git", TAP)
    check("There is a list of its own", code == 0, why[-500:])
    try:
        tap = brew("--repository", TAP)[1].splitlines()[-1]
        systems.write(f"{tap}/Formula/bloodql.rb", recipe(f"file://{FILE}", good, version))
        # The first time it installs its own tools and says so at length, which would hide what it has to say.
        brew("style", f"{TAP}/bloodql")
        code, why = brew("style", f"{TAP}/bloodql")
        check("Homebrew likes how it is written", code == 0, why[:3000])
        code, why = brew("install", "--formula", f"{TAP}/bloodql")
        check("It installs", code == 0, why[-1500:])
        code, why = brew("test", f"{TAP}/bloodql")
        check("It runs and says its version", code == 0, why[-800:])
        home = brew("--prefix", "bloodql")[1].splitlines()[-1]
        done = subprocess.run(["codesign", "--verify", "--deep", "--strict", f"{home}/BloodQL.app"], capture_output=True, text=True)
        check("The app is whole", done.returncode == 0, done.stderr)
        marks = subprocess.run(["xattr", "-r", f"{home}/BloodQL.app"], capture_output=True, text=True).stdout
        check("Nothing makes the Mac block it", "quarantine" not in marks, marks[:300])
        with open(f"{home}/BloodQL.app/Contents/Resources/package.txt") as f:
            check("Homebrew brings its new versions", f.read() == "manager\n")
        code, why = brew("uninstall", "bloodql")
        check("It goes away again", code == 0 and not os.path.exists(f"{home}/BloodQL.app"), why[-500:])
    finally:
        brew("uninstall", "--force", "bloodql")
        brew("untap", "--force", TAP)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
