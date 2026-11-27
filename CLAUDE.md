# TraceView — guide for AI agents

Qt 6 / C++17 desktop + mobile app (Windows, Linux, Android, macOS/iOS) that
connects to robots over the BTP protocol and shows their telemetry on
dashboards of widgets. Robot firmware is bally_OS; the dongle (hub) is
bally_dongle; the protocol library is BTP (FetchContent, `btp::` namespace).

This file is the map. Read it, then only the files the task needs.

## Reading budget

- Read the `.h` before the `.cpp`. Every header starts with a short comment
  saying what the class is and who it talks to.
- Never read these whole; grep for the symbol you need:
  `lib/core/mainwindow.h`, `lib/protocol/btpbackend.cpp`.
- Never read `CHANGELOG.md`. Read only the section you need of
  `CONTRIBUTING.md` or `docs/*.md` (grep the heading).
- Big classes are split into `<class>_<area>.cpp` files (MainWindow,
  DashboardGrid, AgentAppTools, the chart widgets); each opens with a line
  saying what it holds. Open only the area you need (tables in the module
  `CLAUDE.md`).
- Each big module has its own `CLAUDE.md` (core, dashboard, protocol,
  devices) with a file-by-file map; it loads when you work there.

## Layers (lib/, one static library each)

Dependencies point down; UI code never parses bytes, protocol code never
knows widgets.

| Library | Path | What |
|---|---|---|
| traceview_ui | `lib/core/` | MainWindow, transports, DeviceConnection, panels, Home, MCP app tools |
| traceview_dashboard | `lib/dashboard/` | grid, cells, widget kinds, chart/control styles, scenes |
| traceview_devices | `lib/devices/` | Device model, cards, device dialogs (no protocol, no QSerialPort) |
| traceview_protocol | `lib/protocol/` | BTP session, BtpBackend, manifests, subscriptions, commands, hub binding |
| traceview_backend | `lib/backend/` | `Backend` interface between transports and UI |
| traceview_telemetry | `lib/telemetry/` | protocol-free value types (bindings, history, catalog info) |
| traceview_project | `lib/project/` | `.tvproj` sections, workspaces, dashboard gallery |
| traceview_theme | `lib/theme/`, `include/traceview/` | palettes, stylesheet, DialogChrome/DialogPresenter, icons; ThemeManager/FontManager/appearance headers are public in `include/traceview/` |
| traceview_agent | `lib/agent/` | MCP server (protocol only; features register tools) |
| others | `lib/{ota,updater,diagnostics,diagram,logs,crash,preferences,locale}` | firmware upload, app updates, BTP monitor + notifications, device scripts, .blog viewer, crash report, AppSettings, language |

Data path: Transport (bytes) -> BtpBackend (BtpSession -> ProtocolRouter ->
TelemetryFieldRouter) -> Backend signals -> TopicSampleDispatcher -> widgets.
One DeviceConnection (Transport + Backend) per Device.

## Where to start

| Task | Start at |
|---|---|
| New widget type | `docs/DASHBOARD.md` "Adding a new widget type"; `dashboard/widgetregistry.cpp`; `dashboard/widgetagenthelp.cpp` (required, test fails without) |
| New chart kind or style | `docs/CHART_STYLE.md`; `dashboard/widgets/chartstyle.h`, `chartpainting.h` |
| New control or control style | `docs/CONTROL_STYLE.md`; `dashboard/widgets/controlwidgets.h`, `controlstyle.h` |
| New dialog | `CONTRIBUTING.md` "Dialogs"; `theme/dialogchrome.h`; open with `DialogPresenter`, never `exec()`/`QMessageBox` |
| New MCP tool | `CONTRIBUTING.md` "Exposing features to AI assistants"; the `core/agentapptools_<area>.cpp` of its area; list it in `docs/MCP.md` |
| New app setting | `preferences/appsettings.h` (typed getter/setter + signal); UI in `core/settingspage.cpp` |
| New appearance option | `core/appearancecatalog.h` |
| Transport / connection | `core/deviceconnection.h`, `core/transport.h`, `docs/DEVICES.md` |
| BTP behaviour | `protocol/btpbackend.h`, `docs/PROTOCOL.md` |
| Project file format | `project/projectstore.h`, `project/workspacemanager.h`, `docs/DASHBOARD.md` "Project file" |

## Build and test

```sh
cmake --preset windows-mingw          # or windows-msvc, linux-ninja
cmake --build --preset windows-mingw
ctest --preset windows-mingw --output-on-failure
```

On Windows the tests need Qt's `bin` on `PATH` and `QT_PLUGIN_PATH` set, else
they all die with 0xc0000602. Headless: `QT_QPA_PLATFORM=offscreen`. Run a
subset with `ctest -R 'test_(hub|btp)'`. Tests are Qt Test, one file per
suite, registered in `tests/CMakeLists.txt` with `add_traceview_test()`.

Before a commit of C++: build, run the affected tests, `python scripts/check_style.py`.

## Conventions

- C++17, `.clang-format` (Google-based, 100 columns). `PascalCase` classes,
  `camelCase` functions, `m_` members, `k` constants.
- Every user-visible string in `tr()` inside a `Q_OBJECT` class; source text
  in English; refresh the 8 catalogs with `lupdate` (see CONTRIBUTING.md
  "Translations"). MCP tool text is not translated.
- Edits to the dashboard or devices go through their `QUndoCommand`s.
- Colours from the palette (`ThemeManager`), never hex; fonts via
  `scaledFont()`; icons are Lucide ids through `IconLibrary`.
- Old `.tvproj` files must keep loading: keep the legacy readers (flat
  geometry, pre-tabs configs, gauge `fieldId`, `verticalUnit`).
- Comments say what the code does and why. No task or plan ids (topico,
  TAREFA, PLANO...), no "used to"/"previously" history: that lives in git.
  A header starts with 1-4 lines on what the class is, owns and talks to.
- Branches: Git Flow, `feature/`, `fix/`, `refactor/` off `develop`.
  Commits: Conventional Commits (`feat(scope): ...`). Update `[Unreleased]`
  in CHANGELOG.md for user-visible changes.
- When a file's responsibility changes, update its module `CLAUDE.md` in the
  same commit.
