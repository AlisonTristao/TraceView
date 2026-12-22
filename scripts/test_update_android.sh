#!/usr/bin/env bash
# Installs the previous APK on the running emulator, opens it once, installs
# the new one over it (which Android refuses for another signing key or a
# lower versionCode) and runs the usual startup check on the result.
#   test_update_android.sh <old.apk> <new.apk> <new-version>
set -euo pipefail
old=$(realpath "${1:?old APK}")
new=$(realpath "${2:?new APK}")
version=${3:?new version}
scripts=$(cd "$(dirname "$0")" && pwd)
package=io.github.alisontristao.traceview

field() { adb shell dumpsys package "$package" | tr -d '\r' | sed -n "s/^ *$1=//p" | head -n1; }

adb install "$old"
echo "Installed the previous version: $(field versionName)"
first_install=$(field firstInstallTime)
adb shell monkey -p "$package" -c android.intent.category.LAUNCHER 1 >/dev/null
sleep 15

adb install -r "$new"
[[ $(field versionName) == "$version" ]] ||
    { echo "FAILED: versionName is $(field versionName), expected $version" >&2; exit 1; }
# Unchanged only when Android updated the app in place, keeping its data.
[[ $(field firstInstallTime) == "$first_install" ]] ||
    { echo 'FAILED: the app was reinstalled instead of updated' >&2; exit 1; }
bash "$scripts/smoke_android_apk.sh" "$new"
echo "OK: APK update to $version"
