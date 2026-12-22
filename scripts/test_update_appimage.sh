#!/usr/bin/env bash
# Replaces the previous AppImage with the new one, through TraceView's own
# updater when that version supports it, and checks that it comes back.
#   test_update_appimage.sh <old> <new> <old-self-updates> <new-self-updates>
set -euo pipefail
old=$(realpath "${1:?old AppImage}")
new=$(realpath "${2:?new AppImage}")
old_self_updates=${3:-false}
new_self_updates=${4:-false}
scripts=$(cd "$(dirname "$0")" && pwd)

stage=$(mktemp -d)
folder="$stage/João d'Avila"
target="$folder/TraceView.AppImage"
mkdir -p "$folder"
export QT_QPA_PLATFORM=offscreen APPIMAGE_EXTRACT_AND_RUN=1
export XDG_CONFIG_HOME="$stage/config" XDG_DATA_HOME="$stage/data" XDG_CACHE_HOME="$stage/cache"

# The app itself, not the AppImage runtime around it or the shell waiting to
# relaunch it.
app_pids() { pgrep -f '(AppRun\.wrapped|usr/bin/TraceView)$' || true; }
stop_app() {
    local pids
    pids=$(app_pids)
    [[ -z $pids ]] || kill $pids 2>/dev/null || true
    sleep 2
}
cleanup() { stop_app; rm -rf -- "$stage"; }
trap cleanup EXIT

assert_running() {
    for _ in $(seq 60); do
        [[ -z $(app_pids) ]] || break
        sleep 1
    done
    [[ -n $(app_pids) ]] || { echo "FAILED: $1: TraceView did not start" >&2; ps -ef >&2; exit 1; }
    sleep 15
    [[ -n $(app_pids) ]] || { echo "FAILED: $1: TraceView closed after starting" >&2; exit 1; }
}
assert_is_new() {
    cmp -- "$new" "$target" || { echo "FAILED: $1: the AppImage was not replaced" >&2; exit 1; }
    [[ -x $target ]] || { echo "FAILED: $1: the AppImage is not executable" >&2; exit 1; }
}
self_update() {
    APPIMAGE="$target" python3 "$scripts/run_self_update.py" --package "$new" -- "$target"
}

install -m 755 "$old" "$target"
"$target" &
assert_running 'previous version'
stop_app

if [[ $old_self_updates == true ]]; then
    self_update
else
    install -m 755 "$new" "$target"
    "$target" &
fi
assert_running 'previous version to new version'
assert_is_new 'previous version to new version'
stop_app
echo 'OK: previous version to new version'

if [[ $new_self_updates == true ]]; then
    before=$(stat -c %i "$target")
    self_update
    assert_running "new version's own updater"
    assert_is_new "new version's own updater"
    [[ $(stat -c %i "$target") != "$before" ]] ||
        { echo "FAILED: the new version's updater did not replace the file" >&2; exit 1; }
    echo "OK: new version's own updater"
fi
