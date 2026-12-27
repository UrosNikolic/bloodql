"""Makes the packages that belong to one kind of Linux out of the folder that bin/pack made: .deb, .rpm, AppImage and the recipe for Arch.

    python3 tools/systems.py            all of them
    python3 tools/systems.py deb rpm    only these

Each holds the same program. A word in package.txt tells the app how it was installed, so it knows who brings the next version.
"""
import hashlib
import os
import re
import shutil
import subprocess
import sys
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASE = os.path.join(ROOT, "build", "pack", "BloodQL")
WORK = os.path.join(ROOT, "build", "systems")
OUT = os.path.join(ROOT, "build", "release")
NAMES = {"deb": "BloodQL-linux-x86_64.deb", "rpm": "BloodQL-linux-x86_64.rpm", "appimage": "BloodQL-linux-x86_64.AppImage"}
ABOUT = "The fastest open source database GUI"
LONG = "A desktop app for PostgreSQL, MySQL, SQL Server, SQLite and ClickHouse. Browse and edit tables, write queries, draw the schema and build dashboards. Coding agents can use it through MCP, and you decide what they may do."
SITE = "https://bloodql.com"
SOURCE = "https://github.com/UrosNikolic/bloodql"
# The part of an AppImage that starts it. It needs nothing from the system, not even FUSE 2.
RUNTIME = ("https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64", "2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d")


def version():
    with open(os.path.join(ROOT, "app", "news.blood")) as f:
        return re.search(r'pub const VERSION: str = "([^"]*)"', f.read()).group(1)


def sortable(version):
    """1.0.0-preview.2 comes before 1.0.0 for a package manager only with this sign."""
    return version.replace("-", "~")


def entry(runs):
    """The line in the menu, the same one that the installer of the folder writes."""
    with open(os.path.join(ROOT, "packaging", "linux", "install")) as f:
        whole = f.read()
    text = re.search(r"<<ENTRY\n(.*?)^ENTRY$", whole, re.S | re.M).group(1)
    opens = re.search(r'^opens="(.*)"$', whole, re.M).group(1)
    text = text.replace("$name", "BloodQL").replace("$word", "bloodql").replace("$opens", opens)
    text, changed = re.subn(r"^Exec=.*$", f"Exec={runs} %u", text, flags=re.M)
    assert changed == 1 and "$" not in text
    return text


def about_file():
    """What software centres show."""
    with open(os.path.join(ROOT, "docs", "releases", version() + ".md")) as f:
        date = subprocess.run(["git", "log", "-1", "--format=%cs"], cwd=ROOT, capture_output=True, text=True).stdout.strip() or "2026-12-25"
        notes = [line[2:].strip() for line in f if line.startswith("- ")]
    safe = lambda text: text.replace("&", "&amp;").replace("<", "&lt;")
    return f"""<?xml version="1.0" encoding="UTF-8"?>
<component type="desktop-application">
  <id>io.github.urosnikolic.bloodql</id>
  <metadata_license>CC0-1.0</metadata_license>
  <project_license>MIT</project_license>
  <name>BloodQL</name>
  <summary>{ABOUT}</summary>
  <developer id="io.github.urosnikolic"><name>BloodQL</name></developer>
  <description><p>{safe(LONG)}</p></description>
  <launchable type="desktop-id">bloodql.desktop</launchable>
  <icon type="stock">bloodql</icon>
  <categories><category>Development</category><category>Database</category></categories>
  <url type="homepage">{SITE}</url>
  <url type="bugtracker">{SOURCE}/issues</url>
  <url type="vcs-browser">{SOURCE}</url>
  <screenshots><screenshot type="default"><image>{SITE}/og.png</image></screenshot></screenshots>
  <content_rating type="oars-1.1" />
  <releases><release version="{version()}" date="{date}"><description><ul>{''.join(f'<li>{safe(n)}</li>' for n in notes)}</ul></description></release></releases>
</component>
"""


def write(path, text, mode=0o644):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)
    os.chmod(path, mode)


def tree(root, kind):
    """The files where a system wants them."""
    shutil.rmtree(root, ignore_errors=True)
    home = f"{root}/usr/lib/bloodql"
    shutil.copytree(BASE, home)
    os.remove(f"{home}/install")
    write(f"{home}/package.txt", kind + "\n")
    os.makedirs(f"{root}/usr/bin")
    os.symlink("../lib/bloodql/bloodql", f"{root}/usr/bin/bloodql")
    write(f"{root}/usr/share/applications/bloodql.desktop", entry("bloodql"))
    write(f"{root}/usr/share/metainfo/io.github.urosnikolic.bloodql.metainfo.xml", about_file())
    for size, name in (("512x512", "icon.png"), ("scalable", "icon.svg")):
        os.makedirs(f"{root}/usr/share/icons/hicolor/{size}/apps")
        shutil.copy(f"{home}/assets/{name}", f"{root}/usr/share/icons/hicolor/{size}/apps/bloodql{name[4:]}")
    for at, folders, names in os.walk(root):
        os.chmod(at, 0o755)
        for name in names:
            path = os.path.join(at, name)
            if not os.path.islink(path):
                os.chmod(path, 0o755 if path == f"{home}/bloodql" else 0o644)
    return root


def deb():
    root = tree(f"{WORK}/deb", "file")
    docs = f"{root}/usr/share/doc/bloodql"
    write(f"{docs}/copyright", f"Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/\nUpstream-Name: BloodQL\nSource: {SOURCE}\nComment: The licences of everything inside are in /usr/lib/bloodql/licences\n\nFiles: *\nCopyright: 2026 Uros Nikolic\nLicense: MIT\n" + "".join(f" {line}".rstrip() + "\n" if line.strip() else " .\n" for line in open(os.path.join(ROOT, "LICENSE"))))
    size = sum(os.lstat(os.path.join(at, n)).st_size for at, _, names in os.walk(root) for n in names) // 1024
    # The names are the same from Ubuntu 22.04 and Debian 12 on.
    needs = "libc6 (>= 2.35), libgcc-s1, libwayland-client0, libxkbcommon0, libxcb1, libxcb-randr0, libharfbuzz0b, libfontconfig1, libfreetype6, libdbus-1-3"
    write(f"{root}/DEBIAN/control", f"""Package: bloodql
Version: {sortable(version())}
Architecture: amd64
Maintainer: Uros Nikolic <urosnikolic@users.noreply.github.com>
Installed-Size: {size}
Depends: {needs}
Recommends: libvulkan1, mesa-vulkan-drivers, libpam0g, libsecret-tools, xdg-utils
Section: database
Priority: optional
Homepage: {SITE}
Description: {ABOUT}
 {LONG}
""")
    subprocess.run(["dpkg-deb", "--root-owner-group", "-Zxz", "--build", root, f"{OUT}/{NAMES['deb']}"], check=True, stdout=subprocess.DEVNULL)


def rpm():
    root = tree(f"{WORK}/rpm-files", "file")
    top = f"{WORK}/rpm"
    shutil.rmtree(top, ignore_errors=True)
    write(f"{top}/bloodql.spec", f"""Name: bloodql
Version: {sortable(version())}
Release: 1
Summary: {ABOUT}
License: MIT
URL: {SITE}
Recommends: vulkan-loader
Recommends: mesa-vulkan-drivers
Recommends: xdg-utils
Recommends: libsecret
# The library it brings is for itself alone.
%global __provides_exclude_from ^/usr/lib/bloodql/.*$
%global __requires_exclude ^libwgpu_native[.]so
%global debug_package %{{nil}}
%global _build_id_links none
%global __os_install_post %{{nil}}
%global _binary_payload w9.xzdio

%description
{LONG}

%install
cp -a {root}/. %{{buildroot}}/

%files
%defattr(-,root,root,-)
/usr/bin/bloodql
/usr/lib/bloodql
/usr/share/applications/bloodql.desktop
/usr/share/metainfo/io.github.urosnikolic.bloodql.metainfo.xml
/usr/share/icons/hicolor/512x512/apps/bloodql.png
/usr/share/icons/hicolor/scalable/apps/bloodql.svg
""")
    done = subprocess.run(["rpmbuild", "-bb", "--target", "x86_64", "--define", f"_topdir {top}", f"{top}/bloodql.spec"], capture_output=True, text=True)
    if done.returncode != 0:
        sys.exit(done.stderr[-3000:])
    made = [os.path.join(at, n) for at, _, names in os.walk(f"{top}/RPMS") for n in names]
    shutil.copy(made[0], f"{OUT}/{NAMES['rpm']}")


def runtime():
    path = f"{ROOT}/vendor/appimage-runtime"
    if not os.path.exists(path):
        with urllib.request.urlopen(RUNTIME[0], timeout=60) as r:
            data = r.read()
        if hashlib.sha256(data).hexdigest() != RUNTIME[1]:
            sys.exit("The runtime for the AppImage is not the one this was written for.")
        with open(path, "wb") as f:
            f.write(data)
    with open(path, "rb") as f:
        data = f.read()
    if hashlib.sha256(data).hexdigest() != RUNTIME[1]:
        sys.exit(f"{path} is damaged. Remove it and try again.")
    return data


def appimage():
    root = f"{WORK}/BloodQL.AppDir"
    shutil.rmtree(root, ignore_errors=True)
    shutil.copytree(BASE, root)
    os.remove(f"{root}/install")
    write(f"{root}/package.txt", "appimage\n")
    os.symlink("bloodql", f"{root}/AppRun")
    write(f"{root}/bloodql.desktop", entry("bloodql") + f"X-AppImage-Version={version()}\n")
    write(f"{root}/usr/share/metainfo/io.github.urosnikolic.bloodql.appdata.xml", about_file())
    shutil.copy(f"{root}/assets/icon.png", f"{root}/bloodql.png")
    os.symlink("bloodql.png", f"{root}/.DirIcon")
    packed = f"{WORK}/app.squashfs"
    if os.path.exists(packed):
        os.remove(packed)
    subprocess.run(["mksquashfs", root, packed, "-root-owned", "-noappend", "-comp", "zstd", "-Xcompression-level", "19", "-b", "128K", "-no-progress", "-quiet"], check=True)
    target = f"{OUT}/{NAMES['appimage']}"
    with open(target, "wb") as f, open(packed, "rb") as p:
        f.write(runtime())
        shutil.copyfileobj(p, f)
    os.chmod(target, 0o755)


def arch(archive=None):
    """The recipe for Arch. It takes the same archive that everybody downloads, by its checksum."""
    with open(archive or f"{OUT}/BloodQL-linux-x86_64.tar.gz", "rb") as f:
        good = hashlib.sha256(f.read()).hexdigest()
    folder = f"{OUT}/arch"
    write(f"{folder}/PKGBUILD", f"""# Maintainer: Uros Nikolic
pkgname=bloodql-bin
pkgver={version().replace('-', '_')}
pkgrel=1
pkgdesc='{ABOUT}'
arch=('x86_64')
url='{SITE}'
license=('MIT')
depends=('dbus' 'fontconfig' 'freetype2' 'gcc-libs' 'glibc' 'hicolor-icon-theme' 'harfbuzz' 'libxcb' 'libxkbcommon' 'wayland')
optdepends=('vulkan-driver: draw with the graphics card'
            'libsecret: keep passwords in the keyring'
            'xdg-utils: open links and folders'
            'postgresql: back up PostgreSQL databases'
            'mariadb-clients: back up MySQL databases')
provides=('bloodql')
conflicts=('bloodql')
options=('!strip' '!debug')
source=("$pkgname-$pkgver.tar.gz::{SITE}/releases/{version()}/BloodQL-linux-x86_64.tar.gz")
sha256sums=('{good}')

package() {{
    install -d "$pkgdir/usr/lib" "$pkgdir/usr/bin"
    cp -r BloodQL "$pkgdir/usr/lib/bloodql"
    rm "$pkgdir/usr/lib/bloodql/install"
    # This word tells the app that pacman brings new versions.
    echo manager > "$pkgdir/usr/lib/bloodql/package.txt"
    ln -s ../lib/bloodql/bloodql "$pkgdir/usr/bin/bloodql"
    install -Dm644 BloodQL/assets/icon.png "$pkgdir/usr/share/icons/hicolor/512x512/apps/bloodql.png"
    install -Dm644 BloodQL/assets/icon.svg "$pkgdir/usr/share/icons/hicolor/scalable/apps/bloodql.svg"
    install -Dm644 BloodQL/licences/BloodQL.txt "$pkgdir/usr/share/licenses/$pkgname/LICENSE"
    install -Dm644 /dev/stdin "$pkgdir/usr/share/applications/bloodql.desktop" <<'ENTRY'
{entry('bloodql')}ENTRY
}}
""")


def main():
    asked = sys.argv[1:] or [*NAMES, "arch"]
    if not os.path.exists(f"{BASE}/bloodql"):
        sys.exit("bin/pack makes the folder these are made from.")
    os.makedirs(OUT, exist_ok=True)
    tools = {"deb": "dpkg-deb", "rpm": "rpmbuild", "appimage": "mksquashfs"}
    lacks = [tools[k] for k in asked if k in tools and not shutil.which(tools[k])]
    if lacks:
        sys.exit(f"This needs {', '.join(lacks)}.")
    for kind in asked:
        {"deb": deb, "rpm": rpm, "appimage": appimage, "arch": arch}[kind]()
        made = NAMES.get(kind, "arch/PKGBUILD")
        print(f"Made build/release/{made}, {os.path.getsize(os.path.join(OUT, made)) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
