# Contributing

This document defines the branching model, commit conventions, and release
process for TraceView. It applies to all contributors, including the
maintainer, to keep `main` always in a releasable state.

## Repository layout

| Path | Responsibility |
|---|---|
| `src/` | Application entry point. |
| `lib/core/` | Main window, device connections, transports and UI integration. |
| `lib/backend/`, `lib/telemetry/` | Backend contract and protocol-independent telemetry types. |
| `lib/protocol/` | BTP sessions, handshake, manifests, subscriptions, hub binding and channel sealing. |
| `lib/dashboard/`, `lib/devices/`, `lib/project/` | Widgets, device models, workspace persistence and undoable edits. |
| `lib/diagram/` | Per-device JavaScript runtime/editor and the shelved diagram canvas. |
| `lib/ota/`, `lib/updater/`, `lib/diagnostics/` | Firmware upload, application updates and diagnostics. |
| `lib/agent/` | MCP server for AI assistants: tool registry, MCP session, local bridge and the `--mcp` stdio relay. |
| `tests/`, `tools/` | CTest suites and standalone visual/benchmark tools. |
| `resources/`, `translations/` | Assets and translation catalogs. |
| `docs/`, `scripts/`, `.github/workflows/` | Technical documentation, contributor scripts and CI. |

## Building from source

TraceView builds on Windows and Linux. The first CMake configure needs Git
and internet access: BTP, hidapi and mbedTLS are pinned and fetched
automatically, so they do not need separate checkouts.

Clone the repository and run all configure/build/test commands from its root:

```sh
git clone https://github.com/AlisonTristao/TraceView.git
cd TraceView
```

Common requirements:

- CMake 3.21 or newer and Ninja;
- a C and C++ compiler with C++17 support;
- Qt 6 with Widgets, Network, SerialPort, Qml, Multimedia, LinguistTools and, while
  tests are enabled, Test;
- Python 3.9 or newer only for the contributor scripts under `scripts/` (see "Project
  scripts" below).

Qt Qml provides `QJSEngine` for device scripts; the UI uses Qt Widgets.
The declarative development module is required even when you do not use
scripts. Dependency revisions are defined in the root `CMakeLists.txt`
and the fetched BTP project.

### Windows with MinGW

Install a Qt 6 Desktop MinGW 64-bit kit and the matching MinGW and Ninja tools.
In PowerShell, adjust the example paths to the version installed on the machine:

```powershell
$env:QT_ROOT_DIR = "C:/Qt/6.9.2/mingw_64"
$env:Path = "$env:QT_ROOT_DIR\bin;C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\Ninja;$env:Path"

cmake --preset windows-mingw
cmake --build --preset windows-mingw
ctest --preset windows-mingw
./build/windows-mingw/TraceView.exe
```

The compiler and Qt kit must use the same ABI: a MinGW Qt kit cannot be built
with MSVC, or the other way around. `ctest` needs Qt's DLLs on `PATH` (test
binaries aren't deployed the way `windeployqt` deploys the app below); when
found, `windeployqt` runs after the build and copies the required Qt runtime
beside `TraceView.exe` itself, so the last line above works even without Qt
on `PATH`.

BLE does not work in a MinGW build on Windows: Qt's MinGW kit ships no
Windows Bluetooth backend (QtBluetooth logs "Dummy backend running" and
every scan fails). Use the Visual Studio build below to work on BLE; the
released installer is built with MSVC for the same reason.

### Windows with Visual Studio

Install Visual Studio 2022 with the **Desktop development with C++** workload
and a Qt 6 `msvc2022_64` kit:

```powershell
$env:QT_ROOT_DIR = "C:/Qt/6.9.2/msvc2022_64"
$env:Path = "$env:QT_ROOT_DIR\bin;$env:Path"

cmake --preset windows-msvc
cmake --build --preset windows-msvc
ctest --preset windows-msvc
./build/windows-msvc/Debug/TraceView.exe
```

### Linux (Debian/Ubuntu)

Install the compiler, Qt development modules and the native hidapi backends:

```sh
sudo apt update
sudo apt install git cmake ninja-build build-essential pkg-config python3 \
    qt6-base-dev qt6-declarative-dev qt6-svg-dev qt6-serialport-dev qt6-multimedia-dev qt6-tools-dev qt6-l10n-tools qt6-wayland \
    libudev-dev libusb-1.0-0-dev

cmake --preset linux-ninja
cmake --build --preset linux-ninja
ctest --preset linux-ninja
./build/linux-ninja/TraceView
```

On Ubuntu 22.04, replace `qt6-svg-dev` with `libqt6svg6-dev` and
`qt6-serialport-dev` with `libqt6serialport6-dev` in the install command above.

Distribution package names vary. When using a Qt installation outside the
system paths, set its root before configuring, for example:

```sh
export QT_ROOT_DIR="$HOME/Qt/6.9.2/gcc_64"
cmake --preset linux-ninja
```

Opening serial and USB HID devices on Linux also requires OS permissions. Add
the user to the distribution's serial-port group (commonly `dialout`) and
install a device-specific udev rule for HID access; log out and back in after
changing group membership.

Tests and developer-only visual tools are enabled by default. They can be
disabled for a smaller application-only build:

```sh
cmake --preset linux-ninja \
    -DTRACEVIEW_BUILD_TESTS=OFF \
    -DTRACEVIEW_BUILD_TOOLS=OFF
```

The developer account TraceView seeds on first run also comes from configure
time, so no credential lives in the tracked source:

```sh
cmake --preset linux-ninja     -DTRACEVIEW_DEFAULT_ADMIN_USER=operator     -DTRACEVIEW_DEFAULT_ADMIN_PASSWORD='set-your-own'
```

Both default to `admin`. A build left at that default still works, but the
Access menu tells whoever logs in that the shipped password is in use until
it's changed. Treat this as an operator gate rather than a security boundary
either way: the value is compiled in, so anyone with the binary can recover
it.

`CMakeUserPresets.json` is intentionally ignored by Git and can hold
machine-specific overrides without changing the shared presets.

### CI and troubleshooting

[build.yml](.github/workflows/build.yml) configures, builds and runs CTest
on Windows 2025 with MSYS2 UCRT64, Ubuntu 24.04, Fedora 44, Arch Linux and
Linux Mint 22.3. Linux jobs use `QT_QPA_PLATFORM=offscreen`. MSVC is a local
preset, outside this CI matrix. The workflow contains each distribution's
package list.

- If Qt is not found, check `QT_ROOT_DIR` and installed modules. Presets
  pass that root as `CMAKE_PREFIX_PATH`.
- When changing compiler, generator or Qt ABI, use a separate build
  directory through a user preset instead of reusing an incompatible cache.
- If Windows tests cannot load DLLs, put the matching Qt and compiler
  runtime directories on `PATH`; app deployment does not deploy tests.
- On headless Linux, export `QT_QPA_PLATFORM=offscreen` before testing.
  This does not validate native desktop integration.

### Packaging

Produces a Windows NSIS installer or a Linux AppImage from a Release build.
`.github/workflows/release.yml` runs the same steps and publishes the result
as a GitHub Release whenever a `vX.Y.Z` tag is pushed (see "Versioning and
releases" below) -- the commands below are for building a package locally
without cutting a release.

Published package filenames take their version from the release tag, even
if `CMakeLists.txt` still contains an older version. For example, `v3.2.7`
produces `TraceView-3.2.7-windows-x64.exe` and
`TraceView-3.2.7-linux-x64.AppImage`. Local packages default to the CMake
version; the AppImage script also accepts a package version as its second argument.

**Windows (NSIS installer)** — requires [NSIS](https://nsis.sourceforge.io/)
for `makensis.exe`, installed once:

```powershell
winget install --id NSIS.NSIS -e
```

The installer is built with MSVC and the official Qt MSVC kit (the MinGW
kit has no Windows Bluetooth backend). From an **x64 Native Tools Command
Prompt for VS 2022** (or after `vcvars64.bat`), with Ninja and CMake on
`PATH`:

```powershell
$env:QT_ROOT_DIR = "C:/Qt/6.9.2/msvc2022_64"
cmake --preset windows-msvc-release -DTRACEVIEW_BUILD_TESTS=OFF -DTRACEVIEW_BUILD_TOOLS=OFF
cmake --build --preset windows-msvc-release
cd build/windows-msvc-release
cpack -G NSIS
```

The installer bundles the Qt runtime (`windeployqt`) and the VC++ runtime
DLLs (`InstallRequiredSystemLibraries`), so it runs on a machine without Qt
or the VC++ Redistributable installed.

**Linux (AppImage)**:

Install `curl`, `file`, `patchelf`, `desktop-file-utils`, Qt 6 development
packages, OpenSSL 3 runtime (`libssl3`) and `qt6-wayland`. Qt's `qmake6` must be on PATH (or set `QMAKE`).

```sh
cmake --preset linux-ninja-release
cmake --build --preset linux-ninja-release
bash scripts/build_linux_appimage.sh build/linux-ninja-release
```

The script downloads linuxdeploy, linuxdeploy-plugin-qt and the AppImage
runtime (fixed files, checked by SHA-256) into the build folder, installs into a fresh AppDir and produces
`build/linux-ninja-release/TraceView-<version>-linux-x64.AppImage`.
Set `LINUXDEPLOY`, `LINUXDEPLOY_PLUGIN_QT` and `LDAI_RUNTIME_FILE` to use
existing ones.
The Qt plugin bundles libraries, plugins and translations; see its
[configuration](https://github.com/linuxdeploy/linuxdeploy-plugin-qt).
The legacy manual Qt bundling script has been replaced by linuxdeploy.
OpenSSL is included explicitly because Qt loads its TLS backend dynamically.

Release packaging uses Ubuntu 22.04 for its older glibc baseline. Targets
still need compatible glibc and the desktop graphics stack, but no system Qt.
Use `--appimage-extract-and-run` where FUSE is unavailable.

The release workflow gates publication on headless startup smoke tests in
Ubuntu, Fedora, Arch and Mint containers with no system Qt. Run the same check
locally with `bash scripts/smoke_linux_appimage.sh <artifact.AppImage>`.
Before releasing, also check X11/Wayland, translations, networking and device access
on desktop installations.
Test an update between two AppImages in a writable folder: verify the checksum,
replacement at the original path, executable permission and relaunch. Repeat
with spaces/apostrophes in the path and a read-only destination. Development
builds refuse installation. Older TGZ releases require a manual first migration.

## Branch model

TraceView follows a Git Flow variant with two permanent branches:

| Branch    | Purpose                                                                 | Protection |
|-----------|--------------------------------------------------------------------------|------------|
| `main`    | Release history; tag release commits and keep the branch buildable. | Policy: protected — no direct pushes, merge via PR only. |
| `develop` | Integration branch for the next release. All finished features land here first. | No direct pushes to shared history; prefer PRs. |

Supporting, short-lived branches are created off `develop` (or off `main` for
hotfixes) and deleted once merged:

| Branch pattern     | Base       | Merges into         | Use |
|---------------------|-----------|----------------------|-----|
| `feature/<slug>`    | `develop` | `develop`            | New functionality. |
| `fix/<slug>`        | `develop` | `develop`            | Bug fixes that aren't urgent. |
| `refactor/<slug>`   | `develop` | `develop`            | Internal restructuring, no behavior change. |
| `release/x.y.z`     | `develop` | `main` and `develop` | Stabilization/QA before a release (version bump, changelog, no new features). |
| `hotfix/x.y.z`      | `main`    | `main` and `develop` | Urgent fix against a released version. |

`<slug>` is short, kebab-case, and describes the change (e.g.
`feature/serial-telemetry-source`, `fix/plot-buffer-overflow`).

## Commit messages

Commits follow [Conventional Commits](https://www.conventionalcommits.org/):

```
<type>(<scope>): <short summary>

[optional body]

[optional footer]
```

Allowed types: `feat`, `fix`, `refactor`, `docs`, `test`, `build`, `ci`,
`chore`, `perf`. `<scope>` is the affected module (e.g. `serial`, `ui`,
`core`, `protocol`). Example:

```
feat(serial): add reconnect logic for QSerialPort source
```

## Pull requests

- PRs target `develop`, except `hotfix/*` and `release/*`, which target `main`.
- A PR must build (CMake configure + build) before merge; no broken commits
  on `develop` or `main`.
- Keep PRs scoped to one feature/fix. Split unrelated changes into separate PRs.
- Prefer squash-merge for `feature/*` and `fix/*` branches to keep history on
  `develop` linear and readable; use a regular merge commit for
  `release/*` → `main` so the release point is traceable.
- Delete the branch after merge.

## Versioning and releases

TraceView uses [Semantic Versioning](https://semver.org/) (`MAJOR.MINOR.PATCH`):

- `MAJOR` — breaking changes to the telemetry protocol contract or project file format.
- `MINOR` — backward-compatible features (new widgets, new telemetry sources).
- `PATCH` — bug fixes, no new functionality.

Release flow:

1. Cut `release/x.y.z` from `develop`. Bump `CMakeLists.txt` project version,
   turn `CHANGELOG.md`'s `[Unreleased]` section into `[x.y.z] - YYYY-MM-DD`
   and start a fresh empty `[Unreleased]` section, fix only
   release-blocking bugs on this branch.
2. Run `python scripts/check_style.py` and `python scripts/smoke_test.py`
   (see "Project scripts" below), plus `ctest` in the build directory (see
   "Tests" below), and fix whatever they flag. Refresh the translation
   catalogs and confirm none has unfinished entries (see "Translations"
   below).
3. Merge `release/x.y.z` into `main`, then tag the merged release commit:

   ```sh
   git switch main
   git pull --ff-only origin main
   git tag -a vx.y.z -m "TraceView x.y.z"
   git push origin vx.y.z
   ```

   Replace `x.y.z` with the version verified in `CMakeLists.txt`.
   [release.yml](.github/workflows/release.yml) publishes the Windows and
   Linux packages, `SHA256SUMS.txt` and generated release notes. It currently
   sets `--prerelease` unconditionally. The updater examines the first
   entry in the release list, including prereleases; this flag does not
   exclude a build from update notifications.

   After publication, the workflow deletes other GitHub releases and their
   assets in the same `MAJOR.MINOR` line, preserving Git tags. Account for
   this before publishing an older patch or rebuilding a release.
   Before publishing, [update-test.yml](.github/workflows/update-test.yml)
   installs the previous release on Windows, macOS, Android, AppImage and
   Flatpak and updates it to the new packages; a failure there stops the
   release. After publishing, `verify-published` checks that the release list
   and the public Flatpak repository (GitHub Pages, branch `gh-pages`) serve
   the new version. Never delete `gh-pages`: GitHub turns Pages off with it.
   The packaging workflow does not run CTest: complete the test gate before
   pushing the tag. Download and launch the packaged builds on clean target
   systems to check bundled runtime dependencies.
4. Merge `release/x.y.z` back into `develop` so the version bump and any
   last-minute fixes aren't lost.
5. Delete `release/x.y.z`.

Hotfixes follow the same pattern starting from `main` instead of `develop`.

Tag names must match `CMakeLists.txt`'s `project(... VERSION x.y.z)` exactly
(`vx.y.z`) -- `UpdateChecker` compares a release's tag against the running
build's own version, so a mismatched tag either hides a real release or
advertises one that isn't there. (`v2.16.0` in this repo's history is a
known-bad tag cut before this check existed and does not match any real
`CMakeLists.txt` version; leave it alone unless you're specifically cleaning
up tag history, since nothing depends on it today.)

## Code style

- C++17, formatted with the repository's `.clang-format` (Google-based,
  100-column limit) — run `clang-format -i` before committing.
- Qt naming conventions: `PascalCase` for classes, `camelCase` for methods and
  variables, `m_` prefix for private member variables, `k` prefix for
  constants (matches `include/traceview/version.h.in`).
- Keep protocol/transport code (anything talking to a serial port or parsing
  telemetry frames) isolated from UI code — see
  [docs/ECOSYSTEM.md](docs/ECOSYSTEM.md) for why this boundary matters across
  the Bally ecosystem.
- No new abstractions or configuration options without a concrete use case;
  avoid speculative generality.

For repository-wide mechanical formatting, record the formatting commit in
`.git-blame-ignore-revs`. Keep semantic edits out of that commit.

## Dialogs

Every window TraceView opens is built from the same parts, so they all look
like one app. The parts live in
[`lib/theme/dialogchrome.h`](lib/theme/dialogchrome.h). The TraceKit panel
(`lib/devices/tracekitdialog.cpp`) and Settings (`lib/core/settingspage.cpp`)
are the reference implementations. All colours and shapes come from the app
stylesheet (`lib/theme/stylesheet.cpp`, "Dialog chrome"). That way every
dialog follows the palette and the frame style: Square and Chamfered make
them square too. Spacing and corner sizes are the constants in
[`lib/theme/metrics.h`](lib/theme/metrics.h), never loose numbers. The full
visual standard (scale, contrast, mouse states, how to take pictures of the
app) is the skill
[`ui-design`](.claude/skills/ui-design/SKILL.md).

### Skeleton

```cpp
MyDialog::MyDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(tr("Thing"));                 // the presenter's top bar on a phone

    auto* header = new DialogHeader(tr("Thing"), tr("What it is, one line"), this);
    header->badge()->setStatus(tr("Connected"), StatusBadge::Tone::Success);  // optional

    // ... content ...

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    QVBoxLayout* layout = DialogChrome::setupRootLayout(this);  // standard margins/spacing
    layout->addWidget(header);
    layout->addWidget(content, 1);
    layout->addLayout(DialogChrome::footer(buttons, {addButton, removeButton}));
}
```

Open it with `DialogPresenter::exec(dialog, Style::Card)` for short dialogs
(messages, prompts, About) or `Style::Page` for big ones. Use
`DialogPresenter::show` for non-modal ones. Never call `dialog.exec()` or
`dialog->show()` directly, and never use `QMessageBox`/`QInputDialog`: use
`DialogPresenter::question/information/warning/confirm/getText` instead. On
Android and in the compact preview, the presenter is what puts the dialog
inside the app instead of in a stray window.

### Parts

| Need | Use |
|---|---|
| Title + one-line description at the top | `DialogHeader` (hides its title while embedded: the presenter's top bar shows it) |
| Connection or state pill | `DialogHeader::badge()` or a standalone `StatusBadge` |
| Several pages | `NavSidebar` (Lucide icon ids, `setCompact(true)` on phone width) + `QStackedWidget`; each page starts with `DialogHeader(..., DialogHeader::Level::Page)` if it needs a title |
| Group of related content | `DialogCard` (caption + surface panel); `QGroupBox` + `QFormLayout` for plain forms |
| Secondary text, status lines | `DialogChrome::hintLabel()` |
| Main action of a page | `DialogChrome::setButtonVariant(button, "primary")`. Use one per page at most |
| Destructive action (delete, erase, reset) | `setButtonVariant(button, "danger")` |
| Bottom row | `DialogChrome::footer(buttonBox, {page actions...})`: page actions on the left, standard buttons on the right |

### Rules

- **No local stylesheets for chrome.** Never call `setStyleSheet()` to colour a
  title, badge, card or button. If a dialog needs a look the parts don't
  have, add it to the "Dialog chrome" block of `stylesheet.cpp` (keyed by
  object name or a dynamic property) and to `dialogchrome.h`, so the next
  dialog gets it too. A widget-specific rule that really is one of a kind
  (the Firmware page's drop zone) may stay local. Pass it through
  `scaleStyleSheetRadii()` so it follows the frame style.
- **Colours come from the palette.** Use `ThemeManager::instance().currentTheme()`
  tokens (`danger`, `success`, `textSecondary`...), never hex values.
- **Font sizes go through `scaledFont()`**, never `font-size: Npt` in QSS
  (Android fonts are pixel-sized). For headings use `DialogHeader`, not
  `<h2>`/`<b>` rich text.
- **Monospace** text uses `QFontDatabase::systemFont(QFontDatabase::FixedFont)`,
  not a family name like `"Consolas"` or `"Monospace"`.
- **Icons** in dialog chrome are Lucide ids (`"lucide:wifi"`) through
  `IconLibrary`. Don't use emoji or Unicode glyphs as icons.
- **Spacing** uses the `DialogChrome::k*` constants. Don't use new magic
  numbers for margins.
- **Footer**: every dialog has one. Use `QDialogButtonBox` with standard
  buttons (Close for tool windows, Ok/Cancel or Save/Cancel for editors), so
  each platform orders them its own way.

## Crash reports

`lib/crash/` keeps a "session-<pid>.running" marker while each instance runs. If it is
still there on the next launch, the previous run crashed and TraceView shows
the crash report dialog then (never inside the crash itself). The native
handler (`crashhandler.h`, one `.cpp` per platform) writes its files to
`<log dir>/crash/<run timestamp>/`: `stack.txt` everywhere it can capture a
stack, plus `minidump.dmp` on Windows. Android and iOS use the stub (no stack,
the dialog still shows the log).

To test it, turn on Developer mode and use **Debug → Force crash**, then start
TraceView again: the dialog should open with the stack under "Technical
details".

Rules for the platform files:

- **Inside the handler: no Qt, no malloc/new, no locks**, no printf or
  iostreams. Only async-signal-safe calls (POSIX) or plain Win32 calls on
  static buffers (Windows). Paths, buffers and the alternate stack are
  prepared in `install()`.
- Release builds need their symbols for a readable stack: keep the PDBs
  (Windows) and the `.debug` files (Linux) as CI artifacts for every release,
  and load them next to `minidump.dmp` or use them to symbolise `stack.txt`.

## Translations

TraceView ships eight catalogs under `translations/` (`pt_BR`, `es`, `fr`,
`de`, `it`, `ru`, `zh_CN`, `ja`). English is the source language. A language
change applies after a restart (`LanguageManager` persists it; widgets are
not retranslated live).

Rules for UI text:

- Wrap every user-visible string in `tr()` inside a `Q_OBJECT` class, or in
  `QCoreApplication::translate("Context", "...")` / `QObject::tr()` elsewhere.
  A class without `Q_OBJECT` must not call its own `tr()`: at runtime it
  looks up the base class's context, so the translation never matches
  (`lupdate` warns "lacks Q_OBJECT macro").
- Write the source text in English, never in another language.
- Don't translate at static-initialization time (a file-scope
  `const QString k... = tr(...)`), and don't touch a singleton that builds
  display names (`ThemeManager`, `FontManager`, ...) before
  `LanguageManager::applyCurrentLanguage()` runs in `main.cpp`. Both run
  before the translator is installed and stay in English.
- Text with a count uses `tr("%n device(s)", nullptr, n)`. The English
  singular and plural live in `translations/traceview_en.ts`, which holds
  only those entries (the second `lupdate` below adds yours).
- Leave pure formatting out of `tr()` (`"%1%2"`, `"--"`, `"0x0003"`).
  Protocol identifiers (`HELLO`, `SUBSCRIBE`, `source_id`, ...) stay in
  English inside translated sentences.

After adding or changing UI text, refresh the catalogs from the repository
root and translate every new entry in all eight languages:

```sh
lupdate -no-obsolete -locations relative src lib include \
    -ts $(ls translations/*.ts | grep -v traceview_en.ts)
lupdate -no-obsolete -pluralonly -locations relative src lib include \
    -ts translations/traceview_en.ts
```

Use the Qt install's own `lupdate` (for example
`C:/Qt/6.9.2/mingw_64/bin/lupdate.exe`). Don't use the CMake
`update_translations` target: it only scans the sources compiled in the
current configuration, so with BLE off it marks the BLE strings obsolete,
and `-no-obsolete` would then delete their translations.

A catalog is complete when it has no unfinished entries:

```sh
grep -c 'type="unfinished"' translations/*.ts   # every count must be 0
```

Missing entries don't fail the build. The string just shows in English, so
check this before every release.

## Project scripts

Two Python scripts under `scripts/` help keep `develop` releasable. Neither
runs as a Git hook — CMake builds and the Qt Test suite run in CI on Windows
and Linux instead (see `.github/workflows/build.yml`); run these by hand
before cutting a release, or any time you want a sanity check after a change.
Both scripts currently use only Python's standard library. Their shared
`_bootstrap.py` supports dependency installation, but the current empty
requirement lists do not create a virtual environment or install packages.

- `python scripts/check_style.py` — checks the C++ source against the
  "Code style" rules above: runs `clang-format` in check mode if it's on
  `PATH`, plus heuristic checks for `PascalCase` classes, `k`-prefixed
  constants, and `m_`-prefixed member variables. Best-effort (regex-based,
  not a real C++ parser) — it doesn't check function/parameter naming.
  Covers `src/`, `lib/`, `include/`, `tests/` and `tools/`, and excludes
  two things whose bytes belong to someone else: `lib/vendor`
  (reformatting vendored code turns the next upstream update into a merge
  conflict) and `include/bally_channels.h` (one of three byte-identical
  copies across the Bally repositories, hash-checked in each — see
  `tests/test_ballychannels.cpp`). Note that `clang-format` is not on
  `PATH` by default on a Qt install; it ships at
  `Tools/llvm-mingw*/bin/clang-format.exe`, and the check warns and skips
  the formatting half if it can't find it.
- `python scripts/smoke_test.py` — selects `windows-mingw` or `linux-ninja`
  for the host, builds the project and launches the resulting TraceView
  executable to confirm it doesn't crash on startup. Pass `--preset NAME` to
  use another shared or user preset. This is a build + launch smoke test, not
  a UI regression suite — it doesn't click anything inside the app. For now,
  verifying dashboard behavior (drag, resize, save/load) after a change is
  still the manual walkthrough in [docs/DASHBOARD.md](docs/DASHBOARD.md).

## Tests

Automated unit tests live under `tests/`, written with Qt Test (`Qt6::Test`)
— one `QObject`-derived test class per file, built as its own executable and
registered with CTest (see `tests/CMakeLists.txt`). They build as part of the
normal CMake configure/build (`TRACEVIEW_BUILD_TESTS`, default `ON`; pass
`-DTRACEVIEW_BUILD_TESTS=OFF` to skip if `Qt6::Test` isn't installed). Run all
of them with the matching preset (`ctest --preset windows-mingw`,
`ctest --preset windows-msvc` or `ctest --preset linux-ninja`), or run CTest
from a configured build directory. On a headless Linux host, set
`QT_QPA_PLATFORM=offscreen`. Like the app itself, Windows test binaries need
the matching Qt runtime on `PATH`; `CMakeUserPresets.json` can carry those
machine-specific environment overrides.

The authoritative suite list is [tests/CMakeLists.txt](tests/CMakeLists.txt).
Coverage includes BTP framing/session lifecycle, handshake, manifests,
subscriptions, hub binding/endpoints, device presence, transport error
paths, project persistence, dashboard widgets, telemetry buffers, OTA/mDNS
logic, updater logic and diagnostics. The shared `bally_channels.h`
contract has a dedicated hash check.

List or run a focused subset with the matching host preset:

```sh
ctest --preset windows-mingw -N
ctest --preset windows-mingw -R 'test_(hub|btp)' --output-on-failure
```

Tests use synthetic frames and controlled failure paths. They do not
establish real Serial/USB HID operation, ESP-NOW range, mDNS discovery or
firmware-flash compatibility. `BtpBackend` is exercised indirectly through
hub and connection tests; it has no dedicated suite.

### Validation before a pull request

1. Configure and build with the appropriate preset, then run its CTest suite.
2. For C++ edits, run `python scripts/check_style.py`. Ensure `clang-format`
   is available before reporting formatting as checked.
3. For startup, dependency or UI changes, run
   `python scripts/smoke_test.py --preset windows-mingw` (or the matching
   host preset). It configures/builds, launches the app, checks that it stays
   alive briefly and terminates it. It does not exercise UI flows.
4. For dashboard/project changes, open `example.tvproj`, edit properties,
   drag/resize widgets, undo/redo, save a separate copy and reopen it.
   Verify layout, bindings and device configuration persistence.
5. For connection changes, check the affected real transport. For hub
   changes, check child discovery, reconnect and independent robot restart.
   For OTA changes, follow [docs/OTA.md](docs/OTA.md). Device script changes
   need manual checks of callbacks, timers and outbound actions.
6. Describe the observable change, affected layers, checks run and remaining
   hardware/platform validation in the PR. Update `[Unreleased]` in
   `CHANGELOG.md` for user-visible behavior changes.

The full main window, OTA/update flows and native desktop integration still
need manual checks. For documentation-only changes, verify commands and
links against the repository; rebuilding unchanged C++ is unnecessary.

Visual tools are enabled by `TRACEVIEW_BUILD_TOOLS`. They are separate
executables, excluded from installed packages and CTest. For example:

```sh
cmake --build --preset windows-mingw --target chart_preview
```

On Windows, run
`build/windows-mingw/tools/chart_preview/chart_preview.exe`; on Linux,
`build/linux-ninja/tools/chart_preview`. See
[tools/CMakeLists.txt](tools/CMakeLists.txt) for available targets.

## Scope of "features"

Given TraceView's role in the Bally ecosystem (see
[docs/ECOSYSTEM.md](docs/ECOSYSTEM.md)), a "feature" is expected to state,
in the PR description, which layer it touches:

- **Transport** — how bytes arrive (Serial, USB HID and hub channels).
- **Protocol** — how bytes are decoded into telemetry records.
- **Presentation** — how decoded records are displayed (plots, log view,
  robot state view).

This isn't enforced by tooling, just a convention to keep changes reviewable
and to prevent transport/protocol assumptions from leaking into UI code.

## Exposing features to AI assistants

AI assistants such as Claude drive TraceView through its MCP server (see
[docs/MCP.md](docs/MCP.md)). Anything a user can do in the UI should be
doable by an assistant too, so a feature isn't finished until it is exposed:

- **A new user-facing action** (create, edit, run, read something) registers
  an MCP tool, or extends an existing tool's arguments, in the same PR. Tools
  are registered into the `ToolRegistry` by the layer that owns the feature:
  `lib/core/agentapptools.cpp` for what MainWindow does, the module's own
  code for a module. `lib/agent/` stays protocol-only and never learns about
  a feature.
- **A new widget type** needs an entry in `lib/dashboard/widgetagenthelp.cpp`
  describing its config. `test_widgetregistry` fails without one.
- **A changed config, file format or behavior** updates the tool descriptions
  and `widgetAgentHelp()` text that describe it, the same way you would
  update the UI.

Writing a tool:

- **Name**: `snake_case` verb + noun (`add_widget`, `run_simulation`), unique
  in the registry. Declare arguments with `AgentSchema`. The registry rejects
  missing, unknown and mistyped arguments before the handler runs.
- **Description**: written for the model. Say what the tool does, what it
  returns, and which other tool provides the ids it needs. Tool text and
  error results are model-facing English, so they aren't wrapped in `tr()`.
  Anything the user sees (status bar, dialogs) is, as usual.
- **Same path as the UI**: call the operation the menu or panel calls, so the
  UI refreshes the same way. Edits go through the existing `QUndoCommand`s,
  grouped with `beginMacro()` into one undo step per call.
- **Useful results**: return what the model needs to check its work and
  continue: the created object with its id, compiler errors, metrics, or a
  `screenshot`. Use `AgentToolResult::error()` for a failure the model can
  fix; it reads the message and retries.
- **Safety**: set `readOnly` or `destructive` truthfully. Anything that can't
  be undone, or that touches real hardware (sending commands to a robot,
  OTA, connecting a device), asks the user in a dialog first.
- **Long work** (a simulation, a compile): the handler may reply later. Keep
  the `AgentToolReply` and call it exactly once when done, without blocking
  the GUI thread.
- List the tool in docs/MCP.md and cover its logic in a test. Handlers stay
  thin enough that the part worth testing lives in the feature's own code.
