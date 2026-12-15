---
name: new-widget
description: Add a new dashboard widget type (a kind users can place on the grid) to TraceView, or a new kind of an existing family (chart, control, panel). Use when asked to create a widget, a new chart/gauge/control kind, or "something to show X on the dashboard".
---

# New dashboard widget type

The canvas never needs to change: a kind is a `DashboardWidget` subclass
plus one registry entry. Read `lib/dashboard/CLAUDE.md` for the file map.
Pick the closest existing kind as the model and read only it.

| Kind like | Model to copy |
|---|---|
| Visual only, simple config | `widgets/chatwidget.*`, `chatconfigeditor.*` |
| Sends commands (button, slider) | `widgets/controlwidgets.*`; `docs/CONTROL_STYLE.md` |
| Plots telemetry | `widgets/linechartwidget.cpp` + `chartwidgets.h`; `docs/CHART_STYLE.md` "Adding a chart kind" |
| Reads topics it picks itself | implement `TelemetryConsumer` (`dashboard/telemetryconsumer.h`) |
| Per-device text/tabs | `widgets/serialmonitorwidget.*`, `robotlogwidget.*` |

## Steps

1. **Widget**: `lib/dashboard/widgets/<kind>widget.h/.cpp`, subclass of
   `DashboardWidget`. Header comment: 1-4 lines on what it shows and who
   feeds it. Override only what it needs: `setConfig()`,
   `wantsCellHeader()` (false for header-less controls), `viewOptions()` /
   `viewConfigWith()` / `setViewConfig()` for a gear menu (stored under
   `config["view"]`), `headerControls()`, `paintHeaderIcon()`.
2. **Config editor** (if it has settings): `<kind>configeditor.h/.cpp`,
   subclass of `WidgetConfigEditor`. `setConfig()` fills the UI without
   emitting; `config()` serializes; emit `configChanged()` on user edits.
   Device/topic/field pickers: use the combo helpers in
   `widgetconfigeditor.h`.
3. **Register**: in `WidgetRegistry`'s constructor
   (`lib/dashboard/widgetregistry.cpp`):
   `registerType({"my_kind", QCoreApplication::translate("WidgetRegistry", "My Kind"), factory, editorFactory});`
   The type id is stored in project files: snake_case, never renamed later.
4. **Agent help (required)**: add `{"my_kind", "..."}` to
   `lib/dashboard/widgetagenthelp.cpp`, describing every config key the
   way the neighbours do (reuse `kBinding` for telemetry kinds).
   `test_widgetregistry` fails without it.
5. **Layout hints**: add a case to `widgetLayoutHints()` in
   `lib/dashboard/layoutadvisor.cpp` (min/default size, aspect, a one-line
   hint) unless the generic "Any size" fits.
6. **Header icon** (if it shows a header): a glyph in `drawTypeIcon()`,
   `lib/dashboard/dashboardcell.cpp`.
7. **Build files**: add the new files to `traceview_dashboard` in
   `lib/CMakeLists.txt`.
8. **Telemetry** (only if it reads data): bindings are by name
   (`deviceId`, `topicName`, `fieldName`; ids filled by
   `BindingResolver`), never by position. Built-in chart/gauge/text kinds
   are subscribed by MainWindow (`mainwindow_telemetry.cpp`); any other
   kind implements `TelemetryConsumer` and gets subscribed automatically.
9. **Text**: every user-visible string in `tr()` (Q_OBJECT classes) or
   `QCoreApplication::translate()`; English source. Then refresh the 8
   catalogs and translate the new entries (`CONTRIBUTING.md`
   "Translations"); `grep -c 'type="unfinished"' translations/*.ts` must
   be 0 for each.
10. **Test**: a `tests/test_<kind>.cpp` for any pure logic (config
    parsing, data math) registered with `add_traceview_test()` in
    `tests/CMakeLists.txt`. Keep logic out of the paint code so it is
    testable, as `chartdata.h` / `controldata.h` do.
11. **Docs**: one entry in `docs/DASHBOARD.md` "Element kinds"; a row in
    `lib/dashboard/CLAUDE.md`; `[Unreleased]` in `CHANGELOG.md`.

## Rules

- Colours from the palette (`ThemeManager`), never hex; fonts via
  `scaledFont()`; icons through `IconLibrary` (Lucide ids).
- Edits reach the grid only through its `QUndoCommand`s; the widget never
  touches `DashboardGrid`.
- It must work on all three breakpoints (Small/Medium/Large) and with the
  dark and light themes.
- Old project files must keep loading: a new config key needs a default
  when absent.

## Check

Build, then `ctest -R "test_(widgetregistry|<kind>)"` (Windows env in
`CLAUDE.md`), `python scripts/check_style.py`. Ask the user to place one
on the dashboard, resize it across breakpoints and undo/redo; or check it
through the MCP tools (`add_widget`, `screenshot`) if TraceView is running.
