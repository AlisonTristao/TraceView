# Dashboard grid

The dashboard is a Bootstrap-like grid (`DashboardGrid`,
[lib/dashboard/dashboardgrid.h](../lib/dashboard/dashboardgrid.h)). Each
widget (`DashboardItem`) stores its position/size as `x`/`y`/`width`/`height`
fractions (0.0-1.0) of the canvas area, not pixels or cell indices — so a
layout is resolution-independent and stays visually identical (relative to
the canvas) across window resizes, with no clamping or reflow needed.
`DashboardGrid` is the only place that converts those fractions to pixels
(`itemRect()`); a per-breakpoint logical division count (`kGridSpecs` in
dashboardgrid_p.h: 24 columns × 40 rows per screen on a phone, 48 × 60 on a
tablet, 60 × 40 on a notebook) only drives grid-dot painting, drag/resize
snap granularity and default/minimum widget sizes; it is not part of the
persisted model. (Small/Medium `y`/`height` are in pages rather than 0-1 —
see the canvas +/− notes under "Screen-size breakpoints".)

Every item actually stores **three** independent copies of that fraction
geometry, one per screen-size breakpoint (`DashboardItem::small`/`medium`/
`large`, see [dashboarditem.h](../lib/dashboard/dashboarditem.h)) —
see "Screen-size breakpoints" below.

There is no `QLayout` involved — cells are positioned manually
(`setGeometry`) so they can be dragged and resized with the mouse.

## Editing a layout

Editing is Developer-mode only (see `UserModeManager`,
[lib/core/usermodemanager.h](../lib/core/usermodemanager.h)): the lock
toggle, the screen-size button below, and the Layers/Properties panel
show/hide toggle are all hidden in the app's default User mode, unlocked by
logging in via the **Access** menu. A User-mode session can still open a
ready-made dashboard, switch between its existing workspaces, and change
theme/language.

The Dashboard tab's "enable editing" lock toggle (top-right of its toolbar,
next to the device status strip) toggles edit mode in place, rather than
switching to a separate tab:

- Off: widgets are locked in place, no chrome is shown.
- On: each widget gets a header (drag handle + remove button) and a
  resize grip in its bottom-right corner; grid lines are drawn; **Add
  Widget** becomes available.
  - A kind can opt out of the header via `DashboardWidget::wantsCellHeader()`
    (see [dashboard/dashboardwidget.h](../lib/dashboard/dashboardwidget.h)) —
    the control types (push button/toggle/slider, see "Element kinds" below)
    do, since the header would eat a disproportionate share of an
    already-small cell. `DashboardCell` gives that space back to the content
    instead of leaving it blank, and lets a click anywhere in the selected
    body start a move-drag in place of the missing header.

**Add Widget** drops in an instance of the first registered type — no
picker dialog — and selects it immediately (`DashboardGrid::addItem`), so
the properties panel comes up right away with fields ready to edit; the
type, along with everything else, is picked there instead of upfront.

Selecting a widget populates the properties panel
(`PropertiesPanel`, [lib/core/propertiespanel.h](../lib/core/propertiespanel.h)),
a fixed-width panel embedded next to the canvas (not a `QDockWidget` — that
would span the full window height, alongside the ribbon too, instead of
just the canvas). MainWindow wires its `*ChangeRequested` signals to the
matching `DashboardGrid` calls and keeps it in sync via `selectionChanged`
and the undo stack's `indexChanged` (so undo/redo of a property edit
updates the panel too).

Above a divider, three fields are common to every kind:

- **Type** — swaps the widget for a new instance of the chosen type,
  keeping position/size (`DashboardGrid::changeSelectedType`).
- **Name** — the header's display name. Empty falls back to the type's
  registered `displayName` (see `DashboardGrid::displayNameFor` in
  [dashboardgrid.cpp](../lib/dashboard/dashboardgrid.cpp)). Doesn't affect
  `typeId`, `id`, or `key`.
- **Key** — a user-defined, optional string that must be unique across
  items (`DashboardGrid::isKeyAvailable`); rejected edits (duplicate key)
  revert the field and show a status bar message. This is the intended
  handle for wiring a widget up to a live data source later — telemetry
  updates would target a specific widget by `key`, chosen and remembered
  by the user, independent of its display name or type.

Every item also carries a separate, stable `id` (a `QUuid`, assigned once
in `DashboardGrid::addItem` and never shown in the UI) that the grid uses
internally to track cells/drag state/undo commands. `key` is the
user-facing identifier; `id` is not meant to be read or typed by a user.

Below the divider, the panel hosts whatever type-specific settings the
selected type registers — see "Per-type config editor" below. It's edited
and persisted (`DashboardGrid::changeSelectedConfig`/
`selectedItemConfig`, `SetItemConfigCommand`) exactly like Type/Name/Key,
undo/redo and all; types that don't register a config editor just leave
that area empty.

Dragging/resizing snaps to the grid on release. Overlapping another widget is
allowed — only going out of grid bounds is rejected, snapping the widget back
to its last valid position (`DashboardGrid::isPlacementValid` in
[dashboardgrid_layout.cpp](../lib/dashboard/dashboardgrid_layout.cpp)). A brand-new widget
(**Add Widget**) or a pasted one still prefers a genuinely empty spot when
one exists (`DashboardGrid::isPlacementFree`, used only for that automatic
placement), falling back to a spot that may overlap when the canvas is full.

## Layering

Since widgets can now overlap, stacking order matters: whichever one is
"in front" is the one on top and the one a click lands on. Order is simply
each item's position in the project's item list (`DashboardItem` order,
persisted as-is in the `.tvproj` file, see "Project file" below) — the last
item is frontmost, no separate z-index field.

Four actions (in the Layers panel's toolbar, next to Add/Remove) reorder the
selected widget's stacking position, each undoable like every other grid
edit: **To Front** / **Forward** / **Backward** / **To Back**
(`DashboardGrid::bringSelectedToFront`/`bringSelectedForward`/
`sendSelectedBackward`/`sendSelectedToBack` in
[dashboardgrid_edit.cpp](../lib/dashboard/dashboardgrid_edit.cpp), via a new
`ChangeZOrderCommand`).

A **Layers** panel (`LayersPanel`,
[lib/core/layerspanel.h](../lib/core/layerspanel.h)) sits to the left of the
canvas — mirroring the Properties panel's width on the right — listing every
item currently on the grid, front-most first, so one hidden behind another
is never forgotten. Selecting a row selects that item on the canvas exactly
like clicking it directly would: `DashboardGrid::selectItem()` temporarily
raises the selected widget to the very front (purely visual — it does not
touch the persisted stacking order) so it's fully reachable to drag out from
under whatever was covering it; deselecting restores it to its own layer.

## Screen-size breakpoints

Every `DashboardItem` carries three independent geometries, one per
`DashboardBreakpoint` (`Small`/`Medium`/`Large` in
[dashboarditem.h](../lib/dashboard/dashboarditem.h), indexed into a
`std::array` rather than named members) — a phone, tablet and notebook
arrangement of the same dashboard. `DashboardGrid` shows/edits exactly one
at a time (`setBreakpoint()`/`currentBreakpoint()`); switching clears the
current selection and re-lays out every cell from the new breakpoint's own
fractions. A brand-new item is seeded identically across all three until a
developer moves/resizes it in one breakpoint specifically — that edit only
ever touches the breakpoint being shown at the time (see `applyMove()`/
`applyResize()` in
[dashboardgrid_edit.cpp](../lib/dashboard/dashboardgrid_edit.cpp), and note that undo/
redo always targets the breakpoint a move/resize was originally made in,
not whichever one happens to be on screen when Undo is pressed later).

**Developer mode** (see "Editing a layout" above) has a screen-size button
with three icons (phone/tablet/notebook) — a corner widget of the menu bar
(`QMenuBar::setCornerWidget()`, top-right), not the Dashboard tab's own
toolbar, since it isn't specific to that tab being current (unlike the lock/
panels/canvas-height buttons below, which stay in that toolbar). Picking
Small or Medium switches `DashboardGrid` to that breakpoint and shrinks the
canvas into a device-shaped viewport inside the window —
[`DevicePreviewFrame`](../lib/core/devicepreviewframe.h), which hosts the
canvas as its child, centers it at the device's width, and dims the
surround. The TraceView window itself is never touched.

That matters more than it looks. An earlier version previewed by resizing
the OS window instead, which had three problems this replaces: Android has
no resizable window, so the mechanism meant to preview Android did nothing
there; a 360px-wide desktop window at DPR 1.0 is not a phone at DPR 3x, so
fonts and icons sat at the wrong scale relative to the layout being
designed; and remembering the pre-preview window size meant a resize made
*during* a preview was silently discarded on the way out. A viewport inside
the window has none of those — it behaves identically on every host, and
leaves the window alone.

On the Dashboard tab's own toolbar, next to the edit-mode lock, a +/− pair
(`DashboardGrid::growCanvasHeight()`/`shrinkCanvasHeight()`, hidden on
Large and, unlike the screen-size button itself, also hidden whenever the
edit-mode lock is closed — see `MainWindow::updateCanvasHeightButtons()`'s
`editingActive()` check) lets a developer grow that breakpoint's canvas
taller than the device viewport one step at a time, for an arrangement that
needs more vertical room than one screenful. Growing adds grid rows below;
existing widgets keep their on-screen size, because Small/Medium `y`/`height`
are measured in *pages* (one viewport height), not fractions of the whole
canvas. `growCanvasHeight()` only moves a per-breakpoint multiplier (the page
count), and `MainWindow::applyBreakpointViewport()` reads it back to set the
grid's minimum height to viewport × pages, so the dashboard scrolls
vertically inside `m_dashboardScrollArea` while the ribbon and the mobile
`AppNavBar` stay put. That applies to any Small/Medium breakpoint — a
real phone/tablet in User mode as well as the Developer preview. On
Android/iOS the page also scrolls by finger drag (`QScroller`), except while
editing, where a drag moves widgets. Off (canvas exactly one viewport tall)
until the first click; shrinking back past that same first step resets it
fully, and shrinking never cuts off the lowest widget. Each step is an undo
step, so undoing a move also finds the canvas it was made on. Persisted per
breakpoint alongside its layout
(`canvasHeightMultiplier` in the project file, see "Project file" below),
since it's part of how that breakpoint's arrangement was built.

A Developer's pick is sticky: switching, creating or deleting a workspace
keeps whichever breakpoint is on screen (`DashboardLoadBreakpoint::
KeepCurrent` in `MainWindow::loadDashboardJson()`), so moving between
workspaces never flips Small/Medium/Large on its own. Only another click on
the screen-size button, or leaving Developer mode, changes it. Opening or
creating a project (`DeviceDefault`) always starts on the breakpoint this
device's own screen calls for, in either mode.

**User mode** never shows either button and never gets a device frame at
any breakpoint — the real screen already *is* whatever size it is, so there
is no smaller device left to simulate. The breakpoint instead follows the
dashboard's own available width automatically
(`MainWindow::applyAutoBreakpoint()`, driven by the `QScrollArea`
viewport's width against two tunable thresholds), on launch and on every
resize.

Measuring the viewport rather than `QScreen::availableGeometry()` is
deliberate: the screen's width can't change when a window is merely
resized, so a window dragged down to a sliver on a 1920px monitor used to
keep the Large layout and squeeze it, and a developer's preview and a
user's real session were deciding from two different numbers. Both now read
the same one. Because a resize can finally change the outcome, the
thresholds carry a ±`kBreakpointHysteresisPx` dead band measured against
the breakpoint currently active, so dragging a window edge across a
threshold settles instead of flickering between two layouts.

**Known limitation**: pasting an item only repositions the geometry of the
breakpoint currently on screen (see `pasteItem()` in
[dashboardgrid_edit.cpp](../lib/dashboard/dashboardgrid_edit.cpp)); in the other two
it keeps whatever position the copied original had, so a pasted item can
overlap in a layout you aren't looking at.

**Note on the "More options" button** (the status-bar ⋮ that mirrors the
File/View/Access menus): its visibility is *not* a function of the
breakpoint. It keys off `kUsesCompactChrome` in
[mainwindow_p.h](../lib/core/mainwindow_p.h) — a build-time platform check
— because whether `QMenuBar` is a dependable route to those menus is a
property of the platform, not of which dashboard layout is showing. Tying
it to the breakpoint, as an earlier version did, meant a tablet wide enough
to auto-detect Large would lose the ⋮ *and* possibly the menu bar,
stranding the user with no way to reach Access and log in.

## Element kinds

Every item placed on the grid is a `DashboardItem` (id/type/name/key/
position — identical fields regardless of kind) paired with a
`DashboardWidget` subclass that gives it its actual behavior. Each kind
lives in its own module under
[lib/dashboard/widgets/](../lib/dashboard/widgets/):

- **Chart** — `widgets/chartwidgets.h`/`.cpp`. The 3 registered types
  (`dummy_line`, `dummy_bar`, `dummy_gauge`) are throwaway placeholders
  meant to exercise the grid mechanics before real telemetry charts
  exist — replace/remove them once real chart types land. `dummy_line`/
  `dummy_bar` do have a real config editor already —
  `widgets/chartconfigeditor.h`/`.cpp` — covering how a chart's incoming
  data frame and series are shaped, and how the axes are displayed (X as
  sample count or elapsed time = `Ts * N`; Y auto-scaled or fixed
  min/max, with an optional unit label) — settled UI even before the
  charts themselves are real; see "Per-type config editor" below.
  `dummy_gauge` has its own, simpler editor —
  `widgets/gaugeconfigeditor.h`/`.cpp` — since it only ever shows one
  live value: which frame slot it reads (format + index, byte type if
  the frame is raw bytes), a fixed min/max range, unit, and decimals.
  No history/axis settings and no threshold-triggered actions —
  deliberately left out, it only ever reflects the current value.
  How every chart looks (Dashboard, Engineering or Scientific style, axis
  titles and values, overlays) is picked from its header gear menu and
  saved under its config's `"view"` object. The styles, the shared paint
  building blocks and the checklist for a new chart kind are in
  [CHART_STYLE.md](CHART_STYLE.md).
- **Serial Monitor** — `widgets/serialmonitorwidget.h`/`.cpp`
  (`serial_monitor`): a tab strip (`widgets/terminaltabbar.h`/`.cpp`) over
  one
  `widgets/serialterminalwidget.h`/`.cpp` per tab — a
  miniterm/PlatformIO-Serial-Monitor-style terminal with no input line, one
  tab per device. The tabs are plain butted rectangles
  (`|terminal 1|terminal 2|`), every tab the same width (sized to the widest
  label) and labelled by its device's name; the terminal
  surface itself captures the keyboard and emits `sendRequested(QByteArray)`
  per keystroke (immediately, never buffered until Enter), which the widget
  re-emits as `terminalInput(deviceId, bytes)` tagged with the active tab's
  device. `Ctrl+←` / `Ctrl+→` cycle tabs; `Ctrl+C` copies the selection when
  there is one and otherwise sends `0x03` (SIGINT) — output leaves the
  selection alone, copying with `Ctrl+C` or typing ends it; `Ctrl+Shift+C` always
  copies and `Ctrl+Shift+V` pastes the clipboard as typed. The tab list is
  the widget's config — `{ "tabs": [ { "deviceId": … }, … ] }`, edited in
  `widgets/serialmonitorconfigeditor.h`/`.cpp` (add/remove/reorder rows).
  A pre-tabs config (a bare `deviceId`, or none) reads as a single tab, and
  a lone tab hides the strip. The clear button that wipes the visible
  terminal's scrollback is in the cell header, in the corner a chart's gear
  sits in (`HeaderControl::Clear`, see "Header controls" below).
  `core/serialwidgetbridge.h` resolves each tab's device and wires the
  active terminal to its `Backend::sendTerminalIn()` and every bound
  device's `Backend::terminalDataReceived()` back to the matching tab via
  `feedDevice()`, re-deriving all of it on `tabsChanged()`.
- **Robot Log** (`robot_log`) — `widgets/robotlogwidget.h`/`.cpp`. A
  read-only "serial monitor" for one or more robots' LOG channels: the same
  tab strip (`widgets/terminaltabbar.h`/`.cpp`, reused as-is from Serial
  Monitor) and the same cell-header clear button (it wipes the visible tab's
  log) over one `QTableView`/`widgets/robotlogmodel.h`/
  `.cpp` pair per tab — no input line, since LOG has no reply half to type
  into, only firmware output. Each table's columns match `logs/logviewer.h`'s
  offline `.blog` view (Timestamp/Severity/Source ID/Boot ID/Sequence/
  Message), bounded at `RobotLogModel::kCapacity` (oldest dropped first, same
  ring shape as `diagnostics/framelog.h`) rather than a `QTableWidget`'s
  per-item bulk-load shape, since this one appends continuously instead of
  loading a file once. Severity colors the row via `ThemePalette` tokens the
  same way `SerialTerminalWidget`'s ANSI colors do. The tab list is the
  widget's config — `{ "tabs": [ { "deviceId": … }, … ] }`, edited in
  `widgets/robotlogconfigeditor.h`/`.cpp` (add/remove/reorder rows, same
  shape as Serial Monitor's own config editor). A pre-tabs config (a bare
  `deviceId`, or none) reads as a single tab, and a lone tab hides the strip.
  `core/serialwidgetbridge.h` resolves each
  tab's device and wires every bound device's `Backend::logReceived()` to
  the matching tab via `feedDevice()`, re-deriving all of it on
  `tabsChanged()` (the same refresh hook Serial Monitor's inbound wiring
  already uses).
- **Chat** (`chat`) — `widgets/chatwidget.h`/`.cpp`. A message feed in the
  style of early Twitter: flat cards with the author top-left, the text
  below (no avatar), time bottom-left and delivery status (Sending/Sent/Not
  sent) bottom-right, painted by a `QStyledItemDelegate` over a
  `QListWidget`. Below it a compose row: a paperclip (one attachment per
  message, limited to `ChatWidget::allowedAttachmentSuffixes()` and
  `kMaxAttachmentBytes`), a text field and a send button. Visual only for
  now — no transport: `send()` marks the message Sending and a timer flips
  it to Sent; `setMessageStatus()` is the hook a backend will drive. Config
  is `{ "userName": … }` plus `"ownMessagesOnRight"` (default true), edited by ChatConfigEditor; name defaults to "You".
- **Text Board** (`text_board`) — `widgets/textboardwidget.h`/`.cpp`. A
  fixed-pitch, read-only surface for one whole `UTF8` telemetry topic. Every
  sample replaces the previous document, so a formatted status table appears
  to update only its changing numbers rather than scrolling. The painter
  preserves spaces and line breaks, never wraps, and derives one font size
  from the longest line plus the total line count whenever the cell is
  resized. If a sample contains a rectangular block of `0`/`1` rows, the
  board switches to raster mode and shows the block as a square grid (`1` in
  black and `0` in white); non-binary framing lines, such as `FRAME` and a
  dimension line, are omitted. Its config editor selects Device/Source/Text
  topic, requests a
  3000 ms period by default (about 0.33 Hz), and optionally stores waiting
  text shown before the first sample. Only catalog topics whose encoding is
  `UTF8` appear in the picker, though a numeric topic id can still be entered
  before its manifest arrives. `MainWindow` manages its topic subscription
  exactly like a chart/gauge; `TelemetryFieldRouter::textSample` carries the
  validated complete document to `TextBoardWidget::onTextSample()`.
- **Scene** (`scene`) — `scenes/scenewidget.h`/`.cpp`. An animated drawing
  of a physical system, fed by telemetry: one `SceneRenderer`
  (`scenes/scenerenderer.h`) per kind, listed in `SceneRegistry` —
  `furuta` (Furuta pendulum: only `theta1` and `theta2`, drawn over a soft
  sky and a lit floor with the parts' shadows)
  and `diffdrive` (line follower: track, car pose, minimap and compass). Each
  renderer declares its inputs (scalar, array or text, with a default
  topic/field name) and numeric params; the config is
  `{"scene", "bind", "params"}`, one binding per input under `"bind"` (see
  "Telemetry bindings"). **Bind by name** takes an input's default
  topic/field, else the field named like the input — when several topics
  report it, the topic another input already reads (so `theta1` and `theta2`
  come from the same one), else the first. Frames are rendered off the GUI
  thread on the dashboard's repaint tick (`RepaintClock`); in run mode the
  wheel zooms, dragging pans, a double click resets the view, and keys go to
  the scene (the line follower sends commands back to its device). Its
  editor,
  `scenes/sceneconfigeditor.h`, picks the scene kind, binds each input and
  sets the params.
- **Controls** — `widgets/controlwidgets.h`/`.cpp`, one class per kind, each
  placed and adjusted individually (not a multi-button panel — drop as many
  as needed and size each on its own). No cell header (`wantsCellHeader()`
  returns false — see "Editing a layout" above), and each fills its cell
  edge-to-edge (zero layout margins, `QSizePolicy::Expanding` on the
  interactive control) with the base `DashboardWidget`'s normal opaque
  `palette.background` fill — the same color as the canvas behind the cell,
  since `DashboardGrid` never fills its own background — so it reads as "no
  panel" without ever leaving a gap for `DashboardCell`'s border or
  `DashboardGrid`'s edit-mode grid lines to show through (both painted in
  `palette.borderStrong`). An earlier attempt turned `WA_StyledBackground`
  back off instead for genuine transparency; dropped because it needed
  every pixel of the actual control to be opaque to avoid a leak, and
  `QPushButton`'s default vertical size policy is `Fixed`, so it wasn't.
  Also
  resizable much smaller than other kinds (`minHeaderlessColumns`/
  `minHeaderlessRows` in `kGridSpecs`,
  [dashboardgrid_p.h](../lib/dashboard/dashboardgrid_p.h), picked via
  `DashboardCell::hasHeader()` — see "Editing a layout" above), since there's
  no header height to stay legible above:
  - **Push Button** (`push_button`) — a momentary action button.
    `sendRequested()` carries each command and its kind.
  - **Toggle Switch** (`toggle_switch`) — an on/off switch that holds its
    state. `toggled(bool)` fires on each flip.
  - **Slider** (`slider`) — a bounded value control with a live value
    readout beside it. `valueChanged(int)` fires while dragging.
  - **LED** (`led`) — an indicator lamp bound to one telemetry field: lit
    while the value meets a condition, or showing it as a `0xRRGGBB` color.
    It goes out when its device disconnects, until a new reading arrives.

  All four draw in a control style (Dashboard, Engineering, Scientific,
  Panel, Retro): the app-wide one from View → Control Style, or their own
  "Style" in the properties panel. See [CONTROL_STYLE.md](CONTROL_STYLE.md).

  All three have a config editor — `widgets/controlconfigeditor.h`/`.cpp`
  (`PushButtonConfigEditor`/`ToggleSwitchConfigEditor`/`SliderConfigEditor`)
  — covering the device, label text, appearance and commands:
  - **Push Button**: color style; Mode (Momentary sends an On Press and an
    On Release command; Pulse sends only On Press, once per click); Repeat
    While Held (re-fires On Press on an interval); a Long Press command
    that only fires once held past a threshold; Debounce (minimum time
    between triggers); Confirm Before Sending (Pulse only: the editor
    disables it for Momentary, which acts while held. A saved Momentary
    button that has it sends press and release together after Yes).
  - **Toggle Switch**: on/off text, starting state, On Command / Off
    Command sent on each transition, Confirm Before Toggling (the switch
    keeps its position until Yes).
  - **Slider**: min/max/step/default/unit/whether the value is shown, a
    Command template (`{value}` is substituted), and Send mode —
    Continuous (throttled to a max rate while dragging) or On Release.
    Keyboard steps count as released once the keys rest; the mouse wheel
    scrolls the page and never moves a slider.

  The commands are live: `SerialWidgetBridge` (`lib/core`) sends them to the
  widget's device, as `Backend::sendControlCommand()`. A robot answers each
  command, and only four may be waiting for an answer, so the kind of a
  command (`lib/backend/controlcommand.h`) decides what happens when the
  link is busy:

  | Command | When it cannot go out at once |
  |---|---|
  | Press, long press | Refused with a message. It never acts late |
  | Repeat while held | Skipped until the previous one is answered |
  | Release | Waits, and goes out before anything else |
  | Switch position, final slider value | Waits; a newer one replaces it |
  | Slider value while dragging | Only the newest waits, one unanswered at a time |

  If the connection drops, waiting commands are discarded. The exception is
  a release whose press went out: the robot may still be moving, so it is
  sent on reconnect, unless the robot restarted or the same button was
  pressed again. A button that is hidden, removed or edited while held
  sends its release first.

  A switch whose command was refused goes back to its old position. Switch
  and slider positions are kept while you change workspaces, for this
  session only: the project file holds just the starting ones.

`DashboardGrid`, `DashboardItem`, and `PropertiesPanel` treat every kind
identically; only the widget's own implementation differs.

## Header controls

In Run mode the cell header can carry a connection dot before the title and
up to three buttons at its right edge. A widget lists the ones it wants in
`DashboardWidget::headerControls()`:

| Control | Does | Offered by |
|---|---|---|
| `ConnectionDot` | green/red for the widget's device (`DashboardCell::setConnected()`) | charts, gauge |
| `Settings` | the gear menu (`viewOptions()`) | charts, gauge |
| `Clear` | `clearChartData()` | charts, gauge, Serial Monitor, Robot Log |
| `Pause` | `setPaused()` | charts, gauge |

Buttons are packed from the right edge in the order Settings, Clear, Pause,
so a widget offering only Clear gets it where the other kinds have their
gear. A widget with a clear action should offer it here rather than add a
button of its own.

## Adding a new widget type

1. Subclass `DashboardWidget`
   ([lib/dashboard/dashboardwidget.h](../lib/dashboard/dashboardwidget.h))
   in its own file(s) under
   [lib/dashboard/widgets/](../lib/dashboard/widgets/) — one module per
   element kind (chart, serial, button panel, ...). See the existing
   modules listed above for the pattern; whether it paints itself
   (`paintEvent`, like the chart placeholders) or is built from real
   child widgets (`QComboBox`/`QPushButton`/layouts, like the serial
   panel and button panel) is up to what that kind needs.
2. Add the new files to `traceview_dashboard` in
   [lib/CMakeLists.txt](../lib/CMakeLists.txt).
3. Register it in `WidgetRegistry`'s constructor
   ([lib/dashboard/widgetregistry.cpp](../lib/dashboard/widgetregistry.cpp)):
   `registerType({"my_type", "My Type", [](QWidget* parent) { return new MyWidget(parent); }});`

That's it — the **Type** dropdown in the properties panel enumerates
`WidgetRegistry::availableTypes()`, so a new type shows up automatically.
No grid or `MainWindow` code needs to change.

A new **chart** kind should also follow [CHART_STYLE.md](CHART_STYLE.md)
("Adding a chart kind"), so it gets the three chart styles and the header
gear menu for free. Any widget can have a gear menu: return its entries from
`DashboardWidget::viewOptions()` and apply them in `viewConfigWith()`/
`setViewConfig()`. `DashboardGrid` stores the result under the item's
`config["view"]`, and keeps it when the properties panel edits the rest of
the config.

## Per-type config editor

A type can optionally show its own settings below the properties panel's
divider (see "Editing a layout" above) — the chart types' data-frame/series
settings are the first example. It's opt-in and independent of step 3
above:

1. Subclass `WidgetConfigEditor`
   ([lib/dashboard/widgetconfigeditor.h](../lib/dashboard/widgetconfigeditor.h)):
   implement `setConfig(QJsonObject)` (populate the UI, must not emit
   `configChanged`) and `config()` (serialize current UI state back to
   JSON), and call `emit configChanged()` whenever the user edits
   something. See `widgets/chartconfigeditor.h`/`.cpp` for the pattern,
   including a `QTableWidget` with per-row cell widgets (`setCellWidget`)
   for the series table.
2. Set `WidgetTypeInfo::configEditorFactory` when registering the type:
   `registerType({"my_type", "My Type", myWidgetFactory, myConfigEditorFactory});`

The panel swaps in/out the right editor as the selection or its type
changes, and the JSON it produces round-trips through
`DashboardItem::config` — persisted to the project file and covered by
undo/redo — with no further wiring needed. What that JSON means (parsing
it into an actual data binding) is up to whatever later consumes it; the
editor's only job is capturing the settings.

## Telemetry bindings

A telemetry widget (chart, gauge, text board, audio) binds to one topic of
one device, and a chart or gauge to some of that topic's fields. The config
JSON carries the binding twice — the names the firmware declares, and the
numeric ids they currently have:

```json
{
  "deviceId": "3f0c...",
  "sourceId": "0x1A2B3C4D", "topicId": "0x0105", "topicName": "imu",
  "series": [ { "name": "Accel X", "fieldId": 4, "fieldName": "ax" } ]
}
```

| Key | Where | Meaning |
|---|---|---|
| `deviceId` | top level | The project's `Device` entry (Devices tab) the widget reads from — stable across renames and links. |
| `topicName` | top level, next to `topicId` | The topic's declared name (BTP's TELEMETRY.md, section 3). |
| `fieldName` | each `series` entry (and a pre-multi-ring gauge's top-level `fieldId`) | The field's declared name. |
| `<x>FieldName` | top level, next to `<x>FieldId` | Same, for the audio widget's `seqFieldId`/`rateFieldId`/`samplesFieldId`. |

The **names are the binding**; `sourceId` (derived from the device's MAC),
`topicId` and `fieldId` (handed out by the firmware in declaration order)
are only where those names currently live. They are still written, so older
TraceView versions — which only read ids — keep working, and they are what
a widget falls back to when a name doesn't resolve.

`resolveBindingNames()`
([lib/dashboard/bindingresolver.h](../lib/dashboard/bindingresolver.h))
maps a config onto the catalog of its device: the topic is found by name
(on the config's current source first, then the device's own, then the only
source publishing it — ambiguous otherwise) and the ids are re-pointed at
it, each field id from its field name. A name the catalog doesn't have keeps
its id; a topic name it doesn't have leaves the whole binding on its ids. A
config without names (a project saved before they existed) is looked up by
its ids instead and gains the names, so the next save writes them; one the
catalog doesn't know keeps its ids and nothing is dropped.

`MainWindow::resolveWidgetBinding()` supplies the catalog — the device's
live `Backend::catalogTopics()` while it has one, else the manifest cache
for its own source id, its robot name, or the source the config was last
bound to — and is installed as `DashboardGrid::setBindingResolver()`. Every
config entering the grid goes through it (load, insert/paste, each config
edit and its undo/redo), and `MainWindow::resolveDashboardBindings()` runs it
again over every workspace after a project load and whenever a device's
catalog changes (it connects, or announces a new manifest revision). That
re-run is not an edit: nothing lands on the undo stack. The config editors
carry the names through untouched and drop one only when the user re-points
the id it names; the resolver then names the new id from the catalog. Moving
a widget to another device keeps its names — that is how a dashboard moves
from a simulated device to the real one.

A widget with several bindings keeps each one under `"bind"`, keyed by its
own input name, every entry a binding of its own in the keys above, with its
own `deviceId` (the Scene widget, [scenes/scenewidget.h](../lib/dashboard/scenes/scenewidget.h)):
`resolveWidgetBinding()` resolves the entries one by one. Such a widget is
not one MainWindow knows by type, so it implements `TelemetryConsumer`
([telemetryconsumer.h](../lib/dashboard/telemetryconsumer.h)):
`MainWindow::refreshConsumerSubscriptions()` subscribes every topic its
`topicRequests()` lists (one reference per topic, kept across edits that do
not move it) and forwards the `fieldSample`/`arraySample`/`textSample` of
each Backend it reads from — the scalar samples through the Backend's
`TopicSampleDispatcher`, which hands each sample only to the widgets reading
its topic.

### Configuring from the manifest

A device manifest declares, per field, a name, a unit, an optional range
(min/max, NaN when unbounded), enum labels and an array size. The chart and
gauge editors use the unit and range so a widget does not have to be set up
field by field:

- **+ Add all fields** (chart editor, next to **+ Add series**): adds one
  series for every numeric field (integer, float, bool, enum) of the bound
  topic that no series plots yet. Each series is named after the field, bound
  by `fieldName` and carries the field's `unit`/`min`/`max`; the topic's
  `topicName` is written too. Array fields and fields of an unknown type are
  skipped — a line or bar chart plots one number per sample — and a field
  already plotted, matched by name (or by id for a series with no name yet), is
  not added twice. Then the axes follow: more than one distinct unit among the
  series turns **Automatic axis** on (one Y axis per unit); one shared unit
  fills the Y axis **Unit**, and when every series also declares a range the Y
  axis becomes **Fixed** over the union of the ranges. A Y axis the user has
  already set (non-empty unit, Fixed mode or a range other than 0..100) is left
  alone.
- **Picking one field** in a chart series row or a gauge ring fills what is
  still untouched from the manifest: the chart's Y axis **Unit** while it is
  empty (and the series share one unit), its **Range** while it sits at Auto
  and 0..100 (the mode stays Auto, which already honours declared ranges), the
  gauge's **Unit** while empty and its **Min/Max** while at 0..100. Anything
  the user typed stays, and a field the catalog does not know fills nothing.
  The Audio Analyzer already did the same for its full scale.

An array field (a fixed-size set of readings) cannot be shown element by
element yet: a chart series binds to a field id and ignores the element index
of the sample, so a bar chart cannot give each element its own bar without
carrying the index through the series config, the telemetry history key and
the widget subscriptions.

## Project file

`ProjectStore` ([lib/project/projectstore.h](../lib/project/projectstore.h))
persists the app's project state as a `.tvproj` JSON file made of
independent top-level sections:

```json
{
  "traceview": { "formatVersion": 1 },
  "workspaces": {
    "activeId": "5d8f...",
    "list": [
      {
        "id": "5d8f...", "name": "Default", "icon": "lucide:gauge",
        "dashboard": {
          "items": [
            {
              "id": "...", "type": "dummy_line", "name": "", "key": "",
              "config": {
                "format": "csv", "count": 1,
                "xAxis": { "mode": "samples", "sampleTimeMs": 100.0 },
                "yAxis": { "mode": "auto", "min": 0.0, "max": 100.0, "unit": "", "grid": true },
                "series": []
              },
              "layouts": {
                "small": { "x": 0.0, "y": 0.0, "width": 0.3333, "height": 0.25 },
                "medium": { "x": 0.0, "y": 0.0, "width": 0.3333, "height": 0.25 },
                "large": { "x": 0.0, "y": 0.0, "width": 0.3333, "height": 0.25 }
              }
            }
          ],
          "breakpoint": "large",
          "canvasHeightMultiplier": { "small": 0.0, "medium": 0.0 },
          "verticalUnit": "page"
        }
      }
    ]
  }
}
```

A project holds N named workspaces (`WorkspaceManager`,
[lib/project/workspacemanager.h](../lib/project/workspacemanager.h)), each
wrapping its own independent `DashboardGrid::toJson()`/`fromJson()` payload
under `dashboard` — switching the active one (a chip in the workspace strip above the
canvas, `WorkspaceStrip`,
[lib/core/workspacestrip.h](../lib/core/workspacestrip.h), visible only on the
Dashboard tab) swaps every widget on the canvas for that workspace's own set. `MainWindow` keeps the
active workspace's `dashboard` field in sync with the live grid before every
save or switch (`WorkspaceManager::setDashboardFor`). Opening a `.tvproj`
saved before workspaces existed (no `workspaces` section, only a bare
top-level `dashboard`) migrates that single layout into one `"Default"`
workspace.

Switching destroys the outgoing widgets, but their data does not go with
them. Every chart and gauge in a workspace that isn't showing keeps its
topic subscribed in the background, derived from that workspace's saved
`dashboard` JSON (`MainWindow::syncBackgroundTelemetry()`). Every field any
workspace plots is recorded in `TelemetryHistory`
([lib/telemetry/telemetryhistory.h](../lib/telemetry/telemetryhistory.h)),
up to the largest buffer any of its charts needs. A widget built by a switch
seeds its buffers from that history before going live, so it comes back
already up to date. The header's clear button also clears the history of
the fields that widget plots.

`icon` is optional: an [IconLibrary](../lib/theme/iconlibrary.h) id
(`"lucide:<name>"`, from the vendored [Lucide](https://lucide.dev) set —
refresh it with `tools/import_lucide.py`) that the user picked for the
workspace with `IconPickerDialog`. It is left out until one is picked, and an
id this build doesn't know falls back to the default glyph. The strip shows one
chip (icon + name) per workspace in a horizontally scrolling row, the active
one highlighted; it stays visible in fullscreen and on every screen size. Tap
switches workspace; long-press (or right-click) opens Rename/Change
icon/Delete for a Developer, and a trailing "+" chip adds a workspace. On
mobile (compact chrome: Android, or a Developer-mode Small/Medium preview) the
status bar is replaced by `AppNavBar`
([lib/core/appnavbar.h](../lib/core/appnavbar.h)): Home, Dashboard, Robots
(Developer mode, the Devices tab) and Notifications, with the unread count as
a badge.

An item whose `type` this build doesn't know (a project from a newer
TraceView) is not shown, but the grid keeps its JSON and writes it back
untouched on save, in the same place among the others.

Each item's `layouts` object holds its `small`/`medium`/`large` geometry
(see "Screen-size breakpoints" above); `dashboard.breakpoint` remembers
which one a developer last had selected while editing that workspace. It
is still written but no longer applied on load — the active breakpoint
comes from the device (project open) or carries over (workspace switch)
instead; see `MainWindow::loadDashboardJson()`. `dashboard.canvasHeightMultiplier` holds
Small/Medium's own canvas-growth state (see `DashboardGrid::
growCanvasHeight()` above); `0.0` (the default) means "off, canvas matches
the window" — Large has no entry since it never grows. `verticalUnit:
"page"` marks Small/Medium `y`/`height` as measured in pages; a project
without it stored them as fractions of the whole grown canvas, and
`fromJson()` multiplies them by that breakpoint's page count on load so every
widget stays where it was. A project saved
before per-screen-size layouts existed has a flat `"x"/"y"/"width"/"height"`
per item instead of `layouts`, and neither a `breakpoint` nor a
`canvasHeightMultiplier` field; loading one seeds all three breakpoints
identically from those flat fields and leaves canvas growth off, so it
looks exactly as before until a developer customizes one breakpoint on its
own (`dashboardItemFromJson()` in
[dashboarditem.cpp](../lib/dashboard/dashboarditem.cpp)).

To persist another new kind of config later (e.g. a serial connection
profile), call `ProjectStore::instance().setSection("connection", {...})`
with a new top-level key when saving, and read it back via
`section("connection")` after a load — `ProjectStore` itself doesn't need
to change for this.

**Save Project** / **Open Project** in the toolbar drive this: Save reuses
the last path once one is chosen (prompting via a file dialog only the
first time), Open always prompts.
