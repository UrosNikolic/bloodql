#!/bin/sh
# Installs BloodQL for this user, on a Mac or on Linux. Nothing needs a password.
#   curl -fsSL https://bloodql.com/install.sh | sh
# Early versions go beside the finished one, with settings of their own.
#   curl -fsSL https://bloodql.com/install.sh | sh -s preview
set -eu

main() {
    place="${BLOODQL_PLACE:-https://bloodql.com}"
    case "${1:-}" in
        "") which=latest; title=BloodQL ;;
        preview) which=preview; title="BloodQL Preview" ;;
        *) stop "This installs BloodQL, or early versions of it with the word preview." ;;
    esac
    case "$(uname -s)-$(uname -m)" in
        Darwin-arm64) system="macos arm64"; name=BloodQL.app; goal="$title.app"; folder="${BLOODQL_FOLDER:-/Applications}"; [ -w "$folder" ] || folder="$HOME/Applications" ;;
        Linux-x86_64) system="linux x86_64"; name=BloodQL; goal="$title"; folder="${BLOODQL_FOLDER:-$HOME/.local/opt}" ;;
        *) stop "BloodQL runs on Macs with Apple Silicon and on Linux with x86-64, and this is $(uname -s) $(uname -m)." ;;
    esac
    command -v curl >/dev/null || stop "This needs curl."

    # Each line is the system, the processor, the version, the address, the size and the checksum.
    list="$(curl -fsSL "$place/releases/$which.txt")" || stop "The list of versions could not be fetched. Nothing was changed."
    line="$(echo "$list" | grep "^$system ")" || stop "The list has no file for $system. Nothing was changed."
    version="$(echo "$line" | cut -d' ' -f3)"
    address="$(echo "$line" | cut -d' ' -f4)"
    sum="$(echo "$line" | cut -d' ' -f6)"

    mkdir -p "$folder"
    # Beside its place, so that moving it there is one step.
    work="$(mktemp -d "$folder/.BloodQL.install.XXXXXX")"
    trap 'rm -rf "$work"' EXIT
    echo "Getting $title $version"
    curl -fL --progress-bar -o "$work/file" "$place$address" || stop "The download did not finish. Nothing was changed."
    if command -v sha256sum >/dev/null; then have="$(sha256sum "$work/file" | cut -d' ' -f1)"; else have="$(shasum -a 256 "$work/file" | cut -d' ' -f1)"; fi
    [ "$have" = "$sum" ] || stop "The download is damaged. Nothing was changed."

    mkdir "$work/new"
    if [ "$name" = BloodQL.app ]; then ditto -x -k "$work/file" "$work/new"; program="$work/new/$name/Contents/MacOS/BloodQL"; else tar -xzf "$work/file" -C "$work/new" --no-same-owner; program="$work/new/$name/bloodql"; fi
    said="$("$program" --version 2>&1)" || { echo "$said"; stop "BloodQL $version does not run on this computer. Nothing was changed."; }

    # The archive is the same for both, so the Mac app gets its other name here.
    if [ "$goal" = "BloodQL Preview.app" ]; then "$work/new/$name/Contents/Resources/preview" || stop "The app could not be prepared. Nothing was changed."; fi

    if [ -e "$folder/$goal" ]; then
        # Only an app that came from here makes room.
        if [ "$(cat "$folder/$goal/package.txt" "$folder/$goal/Contents/Resources/package.txt" 2>/dev/null | head -1)" != folder ]; then stop "$folder/$goal is something else, so it was left alone."; fi
        mv "$folder/$goal" "$work/old"
    fi
    mv "$work/new/$name" "$folder/$goal" || { [ ! -e "$work/old" ] || mv "$work/old" "$folder/$goal"; stop "$title could not be put into $folder."; }

    if [ "$name" = BloodQL ]; then
        "$folder/$goal/install" >/dev/null
        echo "$title $version is in the menu. It keeps itself up to date from here."
    else
        echo "$title $version is in $folder. It keeps itself up to date from here."
        open "$folder/$goal" 2>/dev/null || true
    fi
}

stop() { echo "$1" >&2; exit 1; }

main "$@"
