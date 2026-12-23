#!/usr/bin/env bash
set -euo pipefail

# Usage: bash scripts/build_linux_appimage.sh [configured-release-build] [package-version]
[[ $(uname -s) == Linux && $(uname -m) == x86_64 ]] || {
    echo 'AppImage packaging requires Linux x86_64.' >&2; exit 1;
}
build=$(realpath "${1:-build/linux-ninja-release}")
version=${2-$(cat "$build/appimage-version.txt")}
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || {
    echo 'Invalid or missing package version (expected X.Y.Z).' >&2; exit 1;
}
tools="$build/appimage-tools"
mkdir -p "$tools"
# Everything downloaded here ends up in, or builds, what users run, so each file
# is a fixed one: a different file under the same URL stops the build. To move
# to a new version, change the tag and the SHA-256 together.
fetch_tool() {
    local name=$1 url=$2 sha256=$3
    if ! echo "$sha256  $tools/$name" | sha256sum --check --status 2>/dev/null; then
        curl --fail --location --retry 3 "$url" -o "$tools/$name.download"
        if ! echo "$sha256  $tools/$name.download" | sha256sum --check --status; then
            echo "$url is not the expected file (SHA-256 $sha256)." >&2
            rm -f -- "$tools/$name.download"
            exit 1
        fi
        mv "$tools/$name.download" "$tools/$name"
    fi
    chmod +x "$tools/$name"
}
if [[ -z ${LINUXDEPLOY:-} ]]; then
    fetch_tool linuxdeploy-x86_64.AppImage \
        https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage \
        c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
    LINUXDEPLOY="$tools/linuxdeploy-x86_64.AppImage"
fi
if [[ -z ${LINUXDEPLOY_PLUGIN_QT:-} ]]; then
    # The rolling build of commit 9b9fca17: the last numbered release does not
    # deploy Qt 6's Wayland shell integration. When upstream replaces it the
    # check above fails until the new file is reviewed and its hash set here.
    fetch_tool linuxdeploy-plugin-qt-x86_64.AppImage \
        https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage \
        cfc1055b2b9dbc08412b579f20990b7b41a17b61beaa5847dc9477c96c9e9617
    LINUXDEPLOY_PLUGIN_QT="$tools/linuxdeploy-plugin-qt-x86_64.AppImage"
fi
# The code that starts the AppImage. Without it linuxdeploy would download
# whatever is newest while packaging.
if [[ -z ${LDAI_RUNTIME_FILE:-} ]]; then
    fetch_tool runtime-x86_64 \
        https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
        2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
    LDAI_RUNTIME_FILE="$tools/runtime-x86_64"
fi
LDAI_RUNTIME_FILE=$(realpath "$LDAI_RUNTIME_FILE")
export LDAI_RUNTIME_FILE
LINUXDEPLOY=$(realpath "$LINUXDEPLOY")
LINUXDEPLOY_PLUGIN_QT=$(realpath "$LINUXDEPLOY_PLUGIN_QT")
# A fresh AppDir prevents stale libraries entering a new build.
stage=$(mktemp -d "${TMPDIR:-/tmp}/traceview-appimage.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
mkdir "$stage/tools"
# Normalize a supplied plugin filename for linuxdeploy's plugin discovery.
ln -s "$LINUXDEPLOY_PLUGIN_QT" "$stage/tools/linuxdeploy-plugin-qt"
export PATH="$stage/tools:$tools:$PATH"
export QMAKE="${QMAKE:-$(command -v qmake6)}"
export APPIMAGE_EXTRACT_AND_RUN=1
export EXTRA_PLATFORM_PLUGINS="${EXTRA_PLATFORM_PLUGINS:-libqoffscreen.so;libqwayland-egl.so;libqwayland-generic.so}"
export VERSION="$version" ARCH=x86_64

cmake --install "$build" --prefix "$stage/AppDir/usr"
# Let linuxdeploy's AppRun keep its Qt environment setup, then apply our
# platform default before launching TraceView. Explicit user choices win.
mkdir -p "$stage/AppDir/apprun-hooks"
cat > "$stage/AppDir/apprun-hooks/traceview-platform.sh" <<'EOF'
#!/usr/bin/env bash
# XCB is currently more stable for TraceView, including under XWayland.
if [ -z "${QT_QPA_PLATFORM:-}" ]; then
    export QT_QPA_PLATFORM=xcb
fi
EOF
cd "$stage"
export OUTPUT="TraceView-$version-linux-x64.AppImage"
# Qt's TLS backend dlopens OpenSSL, so ldd cannot discover libssl for us.
openssl=$(ldconfig -p | awk '$1 == "libssl.so.3" { if (!path) path=$NF } END { print path }')
[[ -n $openssl ]] || { echo 'OpenSSL 3 runtime (libssl.so.3) is required.' >&2; exit 1; }
"$LINUXDEPLOY" --appdir "$stage/AppDir" --library "$openssl" --plugin qt --output appimage
test -s "$OUTPUT"
chmod +x "$OUTPUT"
mv -- "$OUTPUT" "$build/$OUTPUT"
echo "Created $build/$OUTPUT"
