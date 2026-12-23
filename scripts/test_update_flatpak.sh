#!/usr/bin/env bash
# Installs TraceView from the previously published Flatpak repository, puts
# the new repository at the same address and runs `flatpak update`, with the
# project's real signing key. The Flathub runtime must already be installed.
#   test_update_flatpak.sh <old-repo-dir> <new-repo-dir> <new-version>
set -euo pipefail
old_repo=$(realpath "${1:?old repository}")
new_repo=$(realpath "${2:?new repository}")
version=${3:?new version}
app=io.github.alisontristao.TraceView
remote=traceview-update-test
root=$(cd "$(dirname "$0")/.." && pwd)
stage=$(mktemp -d)
server=""
cleanup() {
    flatpak kill "$app" 2>/dev/null || true
    [[ -z $server ]] || kill "$server" 2>/dev/null || true
    rm -rf -- "$stage"
}
trap cleanup EXIT

published_commit() { cat "$1/refs/heads/app/$app/x86_64/stable"; }
installed_commit() { flatpak info --user --show-commit "$app"; }
assert_starts() {
    local status=0
    timeout 20 flatpak run --user --env=QT_QPA_PLATFORM=offscreen "$app" || status=$?
    [[ $status == 124 ]] || { echo "FAILED: $1 did not stay open (status $status)" >&2; exit 1; }
    flatpak kill "$app" 2>/dev/null || true
}

mkdir "$stage/site"
ln -s "$old_repo" "$stage/site/flatpak"
python3 -m http.server 8123 --bind 127.0.0.1 --directory "$stage/site" >"$stage/http.log" 2>&1 &
server=$!
curl --retry 10 --retry-connrefused --retry-delay 1 -fsS -o /dev/null http://127.0.0.1:8123/flatpak/summary

# The key users have, so a repository signed with another one fails here.
sed -n 's/^GPGKey=//p' "$root/packaging/flatpak/traceview.flatpakrepo" | base64 -d >"$stage/key.gpg"
flatpak remote-add --user --gpg-import="$stage/key.gpg" "$remote" http://127.0.0.1:8123/flatpak/
flatpak install --user --noninteractive -y "$remote" "$app//stable"
[[ $(installed_commit) == "$(published_commit "$old_repo")" ]]
assert_starts 'the previous version'

[[ $(published_commit "$old_repo") != "$(published_commit "$new_repo")" ]] ||
    { echo 'FAILED: both repositories hold the same build' >&2; exit 1; }
ln -sfn "$new_repo" "$stage/site/flatpak"
flatpak update --user --noninteractive -y "$app"
[[ $(installed_commit) == "$(published_commit "$new_repo")" ]] ||
    { echo "FAILED: flatpak update left $(installed_commit) installed" >&2; exit 1; }
flatpak info --user "$app"
assert_starts "version $version"
echo "OK: flatpak update to $version"
