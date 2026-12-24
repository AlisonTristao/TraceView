# TraceView — guide for AI agents

Qt 6 / C++17 desktop + mobile app (Windows, Linux, Android, macOS/iOS) that
connects to robots over the BTP protocol and shows their telemetry on
dashboards of widgets. Robot firmware is bally_OS; the dongle (hub) is
bally_dongle; the protocol library is BTP (FetchContent, `btp::` namespace).

This file is the map. Read only the files the task needs.

## Reading budget

- `.h` before `.cpp`; every header opens with what the class is.
- Big classes are split into `<class>_<area>.cpp` (MainWindow,
  DashboardGrid, AgentAppTools, chart widgets); open only your area. Each
  module has a `CLAUDE.md` with the file map (core, dashboard, protocol,
  devices).
- Grep, don't read whole: `lib/core/mainwindow.h`,
  `lib/protocol/btpbackend.cpp`, `CONTRIBUTING.md`, `docs/*.md`. Never read
  `CHANGELOG.md`.

## Skills (recipes in `.claude/skills/`)

`new-widget`, `new-mcp-tool`, `new-setting`, `release`, `review-standards`,
`ui-design`.
For other tasks: dialogs `CONTRIBUTING.md` "Dialogs"; chart/control styles
`docs/CHART_STYLE.md`, `docs/CONTROL_STYLE.md`; transports
`core/deviceconnection.h`, `docs/DEVICES.md`; BTP `protocol/btpbackend.h`,
`docs/PROTOCOL.md`; project format `project/projectstore.h`.

## Layers (lib/, one static library each; dependencies point down)

| Path | What |
|---|---|
| `lib/core/` | MainWindow, transports, DeviceConnection, panels, Home, MCP app tools |
| `lib/dashboard/` | grid, cells, widget kinds, chart/control styles, scenes |
| `lib/devices/` | Device model and UI (no protocol, no serial/HID/BLE) |
| `lib/protocol/` | BTP session, BtpBackend, manifests, subscriptions, commands, hub binding |
| `lib/backend/`, `lib/telemetry/` | `Backend` interface; protocol-free value types |
| `lib/project/` | `.tvproj`, workspaces, gallery |
| `lib/theme/`, `include/traceview/` | palettes, stylesheet, DialogChrome, icons, ThemeManager/FontManager |
| `lib/agent/` | MCP server, protocol only |
| `lib/{ota,updater,diagnostics,diagram,logs,crash,preferences,locale}` | firmware upload, updates, BTP monitor + notifications, device scripts, .blog viewer, crash report, AppSettings, language |

Data path: Transport -> BtpBackend (BtpSession -> ProtocolRouter ->
TelemetryFieldRouter) -> Backend signals -> TopicSampleDispatcher ->
widgets. One DeviceConnection (Transport + Backend) per Device.

## Build and test

`cmake --preset windows-mingw` (or windows-msvc, linux-ninja), then
`cmake --build --preset ...` and `ctest --preset ... -R 'test_(hub|btp)'`.
Windows tests need Qt's `bin` on `PATH`, `QT_PLUGIN_PATH` and
`QT_QPA_PLATFORM=offscreen`, else they die with 0xc0000602. Before a C++
commit: build, affected tests, `python scripts/check_style.py`.

## Conventions

- `.clang-format` (100 columns); `PascalCase` classes, `camelCase`
  functions, `m_` members, `k` constants.
- User-visible text in `tr()` (Q_OBJECT), English source, 8 catalogs
  refreshed; MCP tool text not translated.
- Dashboard and device edits through their `QUndoCommand`s.
- Colours from `ThemeManager`, never hex; `scaledFont()`; Lucide icons via
  `IconLibrary`; dialogs via `DialogPresenter`, never `exec()`/`QMessageBox`.
- Old `.tvproj` files keep loading: keep the legacy readers.
- Comments say what and why: no task/plan ids, no "used to" history.
- Git Flow (`feature/`, `fix/`, `refactor/` off `develop`), Conventional
  Commits, `[Unreleased]` in CHANGELOG.md for user-visible changes.
- A file's responsibility changes: update its module `CLAUDE.md` in the
  same commit; a procedure changes: update its skill in the same commit.
