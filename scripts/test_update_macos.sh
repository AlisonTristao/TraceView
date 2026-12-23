#!/usr/bin/env bash
# Installs the previous .app, replaces it with the one in the new .dmg the
# way a user does, then checks that TraceView's own updater opens the image.
#   test_update_macos.sh <old.dmg> <new.dmg> <new-version> <old-self-updates> <new-self-updates>
set -euo pipefail
old=${1:?old dmg}
new=${2:?new dmg}
version=${3:?new version}
old_self_updates=${4:-false}
new_self_updates=${5:-false}
scripts=$(cd "$(dirname "$0")" && pwd)
stage=$(mktemp -d)
app="$stage/Applications/TraceView.app"
mkdir "$stage/Applications"
pid=""
volume=""
cleanup() {
    [[ -z $pid ]] || kill "$pid" 2>/dev/null || true
    [[ -z $volume ]] || hdiutil detach "$volume" -force -quiet 2>/dev/null || true
    rm -rf "$stage"
}
trap cleanup EXIT

app_version() { /usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$app/Contents/Info.plist"; }
replace_app() {  # <folder holding TraceView.app>
    rm -rf "$app"
    cp -R "$1/TraceView.app" "$app"
}
install_from_dmg() {
    volume="$stage/volume"
    mkdir -p "$volume"
    hdiutil attach "$1" -nobrowse -readonly -mountpoint "$volume" -quiet
    replace_app "$volume"
    hdiutil detach "$volume" -force -quiet
    volume=""
}
assert_starts() {
    codesign --verify --deep --strict "$app"
    "$app/Contents/MacOS/TraceView" >"$stage/app.log" 2>&1 &
    pid=$!
    sleep 15
    kill -0 "$pid" 2>/dev/null || { echo "FAILED: $1 closed after starting" >&2; cat "$stage/app.log" >&2; exit 1; }
    kill "$pid"; wait "$pid" 2>/dev/null || true
    pid=""
}
# The updater leaves the new image open in Finder; the user drags from there.
self_update() {
    python3 "$scripts/run_self_update.py" --package "$new" -- "$app/Contents/MacOS/TraceView"
    for _ in $(seq 60); do
        volume=$(find /Volumes -maxdepth 1 -name 'TraceView *' | head -n1)
        [[ -z $volume || ! -d $volume/TraceView.app ]] || break
        sleep 1
    done
    [[ -n $volume && -d $volume/TraceView.app ]] ||
        { echo 'FAILED: the updater did not open the disk image' >&2; ls /Volumes >&2; exit 1; }
    replace_app "$volume"
    hdiutil detach "$volume" -force -quiet
    volume=""
}

install_from_dmg "$old"
echo "Installed the previous version: $(app_version)"
assert_starts 'the previous version'

if [[ $old_self_updates == true ]]; then self_update; else install_from_dmg "$new"; fi
[[ $(app_version) == "$version" ]] || { echo "FAILED: version is $(app_version), expected $version" >&2; exit 1; }
assert_starts "version $version"
echo 'OK: previous version to new version'

if [[ $new_self_updates == true ]]; then
    self_update
    assert_starts "version $version after its own updater"
    echo "OK: new version's own updater"
fi
