# Changelog

All notable changes to TraceView are documented here, in the style of
[Keep a Changelog](https://keepachangelog.com/en/1.0.0/). Versions follow
[Semantic Versioning](https://semver.org/) — see `CONTRIBUTING.md` for the
release flow.

## [Unreleased]

## [5.4.1] - 2026-12-24

First published 5.4 version: 5.4.0 was tagged but its AppImage did not build.

### Fixed

- The AppImage package builds again.

## [5.4.0] - 2026-12-24

### Changed

- **Cleaner look**: thinner panel borders, one spacing and corner scale,
  flat ribbon tabs with an accent underline, and buttons that react to the
  mouse, to a press and to keyboard focus.
- The Home tab no longer leaves an empty bar under the ribbon tabs.
- Text over coloured badges and buttons is picked for contrast in every
  palette.

### Fixed

- Badges in the Home example gallery were cut to one letter in a wide
  window.
- "1 device(s)" and similar counts read as a proper singular or plural in
  English.
- The Claude section of Settings no longer runs past the right edge, and its
  command can be scrolled sideways.
- The "Timestamp" title of the Robot Log was cut.

## [5.3.1] - 2026-12-23

First published 5.3 version: 5.3.0 was tagged but its packages did not build.

### Fixed

- The Android and AppImage packages build again.

## [5.3.0] - 2026-12-23

### Added

- The release workflow updates the previous version to the new one on
  Windows, macOS, Android, AppImage and Flatpak before publishing, and checks
  afterwards that the public Flatpak repository serves it.

- **Update log**: `update.log`, next to the session logs, records each update
  attempt (check, download, installer), including what happens after
  TraceView closes. Bug reports carry it.
- When an update fails, or TraceView opens again in the old version after
  one, it says so and offers "Report a problem" and "Download manually".

- "Report a bug" opens the GitHub issue with the report already filled in,
  instead of asking the user to paste it. User folder names are masked.
- Device scripts that arrive in a project file stay off until you accept
  them. Opening the project asks once and names the devices. Your own
  existing projects ask once after this update.
- **Disconnect button** on every device card: Connect, Stop (while it keeps
  retrying) or Disconnect. The status dot still works as a shortcut.
- **AI assistants**: `connect_device` also reports whether TraceView is still
  trying (`connecting`), and disconnecting never asks for permission.

### Changed

- Home reads gallery files only when they change; notification pop-ups
  repaint only while fading.
- "Yes to All" says what it allows and can be taken back in Settings.
- The assistant can open Devices, Firmware update and BTP monitor only in
  Developer mode, or with "Allow everything without asking" on (Devices
  always needs Developer mode).
- Dashboards with many charts use less CPU: charts repaint together and
  receive only their own topic's samples.
- Serial ports are listed less often in the background.

### Fixed

- Updating with unsaved changes: cancelling the question left the installer
  waiting for TraceView to close. It is now asked before starting.
- Windows: refusing the permission prompt left TraceView closed; it opens
  again now.
- Windows: the update never started when the user's folder had an accent or
  an apostrophe; TraceView just closed. Installs with this problem need the
  installer run by hand once.
- "Confirm before sending" and "Confirm before toggling" now ask; they did
  nothing before.
- Releasing a held button always sends its stop command, even when the robot
  is slow to answer, and after a short connection loss.
- A button held while the workspace changes, or while it is removed, sends
  its release.
- Switches and sliders keep their position when you change workspaces, and a
  switch goes back if its command could not be sent.
- The mouse wheel no longer moves sliders; arrow keys now send the value in
  "On release" mode.
- Slider values are sent with all their digits.
- Several commands timing out together are all reported.
- Firmware update: devices connected over BLE, USB or an automatic Wi-Fi
  link no longer lose their address when they restart into the recovery.
- Firmware update: a stalled upload fails after 30 s, and a Cancel button
  stops an upload or the wait for the recovery.
- Firmware update: closing the panel, tab or window during an install asks
  first.
- Firmware update: the file is read again when Install is pressed, and a
  wrong password is asked again in every language.
- Fixed crashes when devices changed behind a firmware dialog, when a device
  reconnected while TraceKit settings were being applied, and when closing
  the app with a TraceKit panel open.
- TraceKit settings show and send large numbers and decimals in full.
- BTP monitor: a failed export now says why; fixed wrong rows once the log
  is full.
- A device script with an endless loop no longer freezes TraceView; it is
  stopped after 2 s. Script timers run at most every 10 ms, 64 at a time.
- Undo, redo and AI edits of a device script now reach the running script,
  and a script that fails to load no longer leaves parts of itself running.
- A device you disconnect stays disconnected, including a robot behind a
  hub.
- Disconnecting or changing the address while a device is still connecting
  now cancels that attempt.
- A robot that stops answering is shown as disconnected even with
  auto-reconnect off.
- Editing a device no longer brings back an old status or loses the identity
  just learned.
- A saved numeric address is used only for the host it was found at; a
  different robot answering there is reported.
- A robot that accepts the connection but never answers is retried less
  often, and its error is shown once.
- Changing a device's connection type no longer leaves a hidden second
  connection.
- Opening a project with a link type the build does not support no longer
  crashes.
- Reopening USB HID no longer shows a working link as disconnected.
- Android: plugging a USB robot back in connects at once.
- Notifications use the device's current name.
- Closing the app with a device connected no longer risks a crash.
- Android: saving a project, or exporting a dashboard, to a file picked in
  the system picker.
- Exporting a dashboard no longer loses the existing file when the copy
  fails.
- Gallery cards show the real number of workspaces and widgets, and the
  first workspace's icon.
- Creating or deleting a workspace shows the right appearance, and a pinned
  look no longer becomes the app-wide one.
- Numbers typed in Settings apply when finished; typing 20 in the recent
  projects limit no longer cuts the list to 2.
- Opening a project from a newer TraceView warns, and Save asks for a new
  file instead of replacing it.
- A dongle or a single damaged frame no longer shows a wrong-password
  warning.
- After a reconnect, reflash or robot swap, the topic list always matches
  the connected device; removed topics disappear.
- Topics the robot had no room for are asked again automatically.
- Charts no longer freeze, nor sessions drop, when the computer's clock is
  corrected.
- A robot that is already streaming can no longer keep its own topic list
  from loading.
- Offline devices show the current firmware version, and a failure to save
  the topic list is reported.
- A damaged record in a .blog file no longer hides the records after it.
- Script bridge and AI assistant answers no longer lose log lines after 500
  lines.
- Script bridge: clients that stop reading, or too many clients, are
  disconnected.
- Fixed a possible crash when a script bridge client drops while data is
  being sent.
- AI assistant access can be turned off in Settings even when an assistant
  started TraceView.
- Deleting a workspace no longer asks when "Allow everything without asking"
  is on.
- A username with spaces around it no longer creates a second account that
  cannot log in.
- Charts: a NaN or infinite sample shows as a gap instead of breaking the
  axis range and the statistics.
- Charts, gauges and LEDs no longer show the previous field's data after
  being bound to another field, topic or device.
- Charts: the info row's span and rate are right after a robot restarts.
- Charts: typing a window limit no longer cuts the history at each digit.
- Terminal: incoming output no longer clears the selection, so Ctrl+C copies
  instead of interrupting the robot; the view stays put when auto-scroll is
  off.
- Terminal: output without line breaks no longer slows the app down.
- Audio: an invalid sample rate from a device can no longer freeze the app,
  and sound comes back after the output device is unplugged.
- LED: goes out when its device disconnects.
- Possible crash when closing the app after editing the dashboard.
- The updater offers the highest version available for your system.
- A server that stops responding no longer blocks update checks.
- Android no longer shows a crash report after an update.
- A Scene widget with an out-of-range parameter in the project file no
  longer crashes or freezes the app.
- Changing a Scene widget to an unknown scene while it was drawing no longer
  crashes the app.
- Widgets of a type this version doesn't know are kept when the project is
  saved.
- The app no longer crashes when a widget goes away while its gear menu is
  open.
- Undoing a delete puts the widget back in its own layer, and changing a
  widget's type keeps its layer.
- Growing or shrinking the phone/tablet canvas can be undone, and undo no
  longer leaves a widget below the canvas.
- A pasted widget always lands inside the canvas of every screen size.
- Projects with repeated widget or workspace ids load correctly.
- AI assistant: the firmware update tools still find a device connected over
  BLE or USB after it restarts into the recovery.
- Updating TraceView while a firmware install is running asks first.

### Security

- Names and messages sent by robots or found on the network are always shown
  as plain text; a crafted robot name could make TraceView load a file or
  network address.
- A topic list relayed unencrypted by a dongle is never used for a direct
  encrypted connection.
- Script bridge: a web page open on the same computer can no longer send
  commands through it.
- AI assistant: asks before changing a device's firmware-update address,
  before an undo or redo that brings back a device's connection or script,
  and before overwriting another project file.
- AI assistant: exported files always keep their own extension.
- Developer passwords are stored with a stronger hash, and a username in the
  settings file no longer logs in. Developers log in once more after
  updating.
- Updates are saved in a private folder and checked again before installing.
- Android no longer backs up app data, which can include saved passwords.

## [5.2.0] - 2026-12-14

### Added

- **Script bridge** (Settings > Connections > Scripts): a TCP port on
  127.0.0.1 where a program on this computer (a controller in C, MATLAB,
  Python) receives every sample of the topics it subscribes to and sends
  commands to the devices, one JSON line per message with no batching, for
  closed loops through TraceView. A subscription can ask the robot for a
  rate in Hz (`"rate"`, default 1 kHz). Off by default; see
  docs/SCRIPT_BRIDGE.md.

### Changed

- **Canvas grid**: the Dots and Grid canvas patterns now draw the snap grid
  itself, at the workspace's precision, and stay the same when the padlock
  opens.

### Removed

- **Android**: the old Keyboard Diagnostics overlay and its Developer Tools
  items, left over from the Backspace fix in 4.11.1.

### Fixed

- **Robots on TCP**: frames bigger than 4096 octets (a robot on TCP sends up
  to 8192) were dropped, so a large catalog or data block never arrived.
- **Large catalogs**: a robot catalog bigger than 4 KB, sent in fragments
  (through the hub or over TCP), was never put together and the robot's
  topics stayed empty.
- **Hub children**: removing a device that talks through a hub, or moving it
  to another hub, now tells the old hub to stop routing that robot to it.
- **Grid precision button**: it stays visible with the padlock closed, since
  changing the precision moves nothing and asks first.

## [5.1.1] - 2026-11-25

### Added

- **Recovery on the device card**: a TCP device that refuses the connection
  or times out is asked for its `/status`; when TraceKit's recovery firmware
  answers, its card in Devices shows an amber dot and "in recovery mode at
  <address>" instead of a plain offline state.
- **Fallback IP**: a field under the TCP row of the device dialog holds the
  address dialed when mDNS does not answer for the `.local` name. It fills
  itself from the last successful lookup and can be edited by hand.

### Fixed

- Leaving recovery took up to a minute to reconnect: every failed dial grew
  the reconnect backoff, and a Connect did not reset it. While the device is
  in recovery TraceView now only polls `/status` every 3 s, dials at once
  when recovery ends, and an explicit Connect always resets the backoff.
- Closing the notification page on the compact layout overflowed the stack
  and crashed TraceView.
- Home now refreshes when it comes on screen.
- Subscriptions keeps the current workspace's look.
- The canvas snap grid (1×/2×/4× precision) only showed with the padlock
  open; in Run mode the Dots/Grid canvas pattern was a separate fixed 24 px
  texture. Dots and Grid now draw the snap grid itself in both modes, so it
  stays the same grid and follows the precision setting.

## [5.1.0] - 2026-11-25

### Changed

- **Workspace strip**: workspaces are now a row of chips (icon + name) right
  above the dashboard, on every screen size. It shows only on the Dashboard
  tab, stays in fullscreen and scrolls sideways when there are many. Tap to
  switch; right-click or long-press opens Rename, Change Icon and Delete, and
  "+" creates one (those in Developer mode only). It replaces the switcher
  at the bottom-right of the window and the phone's workspace dock.
- **Phone navigation**: on a phone or tablet the bottom bar is now app
  navigation: Home, Dashboard, Robots (Developer mode only) and
  Notifications, with the unread count on Notifications. It no longer shows
  the workspaces outside the Dashboard. The bell and the Dashboard's house
  button move into it there.
- The desktop status bar keeps only status: fullscreen, messages, the bell
  and the screen-size selector.
- The Donate dialog uses a random Pix key instead of a phone number.

## [5.0.3] - 2026-11-25

### Removed

- The TraceView wordmark pinned to the window's top-right corner in User
  mode. It cluttered the top of the window; the Home page header and the
  startup screen still show the wordmark.

### Fixed

- Release builds no longer fail when Chocolatey is briefly down while
  installing NSIS (what held 5.0.2 back): the install is retried and falls
  back to NSIS's own installer.

## [5.0.2] - 2026-11-25

### Changed

- **Help menu**: About, Donate, Report a Bug and the developer tools no
  longer sit loose on the menu bar. They are in one Help menu: Report a
  Bug, Open Log Folder, About and Donate for everyone, and a Developer
  Tools submenu (Debug Window, Keyboard Diagnostics, Copy Keyboard Log,
  Force Crash) in Developer mode only. The phone's options menu has the
  same Help submenu.

### Fixed

- Since 5.0.0 the Dashboard opened in the phone layout on every launch in
  Developer mode. The app starts on the Home page, and the screen size was
  measured from the Dashboard while it was still hidden behind it. It is
  now measured when the Dashboard is first shown.

## [5.0.1] - 2026-11-25

### Added

- **Gallery on the Home page**: the dashboard gallery is now a section of
  cards under "Continue where you left off", in User mode too -- User mode
  can open a ready-made dashboard again. Each card shows the dashboard's
  icon, name and how many workspaces and widgets it has, with "Open" on
  the one in use and "Default" on the one that opens at startup.
- **Dashboard icons**: each gallery dashboard can have its own icon, kept
  inside its file so it travels with it; without one it uses its first
  workspace's icon. In Developer mode the card's ... menu (or a
  right-click) has Change icon, Use automatic icon, Rename, Set as default
  and Delete. The "Continue" card shows the open dashboard's icon too. MCP
  `save_to_gallery` takes an optional `icon`, and `list_projects` reports
  each dashboard's icon.

### Changed

- Recent projects, New/Open and Manage gallery stay Developer-only on the
  Home page; the gallery moved out of that section.

## [5.0.0] - 2026-11-25

### Added

- **Home tab**: the app now opens on a Home page instead of straight on the
  dashboard. It shows the open project ("Continue where you left off") and,
  in Developer mode, recent projects, the dashboard gallery and New/Open
  buttons. The startup dashboard is still loaded behind it, and if its robot
  connects within the first seconds the app goes to the dashboard by itself.
  A house button on the Dashboard row leads back (the only way in User mode,
  which has no tab row).
- **Nearby robots**: a list on the Home page of the project's robots with
  their state and a Connect button, plus robots found around the computer
  that the project doesn't have yet (Add, in Developer mode). Finding them
  touches no robot: USB ports by the name a robot gives its USB device,
  Wi-Fi by browsing mDNS for `_btp._tcp` (which bally_OS already
  advertises), and one short Bluetooth scan when permission is already
  granted. It runs only while the Home page is showing.
- **Deep scan** (Developer mode, button only): opens every unidentified USB
  serial port and tries TCP port 44300 on the computer's /24 networks,
  saying HELLO to whatever answers. Opening a port can restart an ESP32, so
  it never runs by itself.
- **Crash report**: when TraceView crashes, the next launch opens
  "TraceView closed unexpectedly" with the version, the system, the last
  200 lines of that run's log and, on Windows, Linux and macOS, the stack
  trace. You can describe what you were doing, copy the report, save it to
  a folder (report, log and minidump) or open a GitHub issue page with the
  report on the clipboard. Nothing is sent automatically. It also says when
  the crash came right after an update. Several TraceView windows can be
  open at once without one taking another for a crash.
- **Report a Bug** (menu bar and the phone's options menu): the same dialog
  for the current run, without a crash.
- **Startup splash**: a small loading card while TraceView starts, so the
  app doesn't look gone while it loads -- including right after an update,
  when it reads "Updated from vX to vY".
- **Update progress window (Windows)**: the self-update no longer installs
  invisibly. After the UAC prompt the installer shows only its progress
  page, "Updating TraceView", keeps the previous install folder and opens
  TraceView again (not elevated) when it's done. A normal install is
  unchanged. This applies from the next update on: updating from 4.x to
  5.0.0 still runs the previous silent path.
- **Force Crash** (Developer mode): crashes on purpose to test the crash
  report.

### Changed

- Releases also publish the debug symbols
  (`TraceView-<version>-windows-symbols.zip` with the PDB,
  `TraceView-<version>-linux-symbols.debug`) as separate assets, so crash
  stacks from release builds can be read. They are not inside the installer
  or the AppImage.

### Fixed

- The 4.18.0 card background and right-click header options, and some AI
  assistant confirmation texts, were missing their translations.

## [4.18.0] - 2026-11-23

### Added

- **Card background**: a new appearance option (Appearance menu, Settings,
  MCP `set_appearance` key `cardBackground`). "None" drops every widget's
  card in Run mode -- no fill, no outline, the content drawn straight on the
  canvas like a printed Scientific chart, including the serial monitor, log
  and chat views. Layout mode keeps the card for arranging; the built-in
  presets bring it back.
- **Card header "On right-click"**: no title strip in Run mode; a
  right-click on the card shows it over the content and another hides it.
  Touch screens get Line instead.

## [4.17.1] - 2026-11-22

### Added

- **Analog gauges**: four new gauge shapes (gear menu, Shape) in the style
  of the analog meter, each in a dark metal bezel with screws. Analog dial is
  a round manometer-like gauge with a chrome ring. Analog VU meter is a
  backlit VU meter per series, side by side. Analog edgewise meter is a tall
  strip meter per series. Analog counter is mechanical digit drums, like an
  odometer.
- **Scientific charts printed on the page**: in Run mode a Scientific chart
  has no card and gets a caption underneath, "Fig. 2 -- Motor current.",
  numbered in reading order across the dashboard; its header appears on
  hover. Bars are hatched, a different hatch per series, and the ring and
  half-circle gauges are drawn as a protractor with a single-line needle.

### Changed

- **Light theme by default**: a fresh install (or one whose saved theme was
  deleted) starts in the Light theme instead of Dark.
- **Scientific controls**: the checkbox is bigger (26 px) and reads as a
  form row -- box, name, dotted leader, state. The slider is a printed
  ruler with a triangle pointing at the value.
- **Analog meter fills its card**: the bezel is now the whole widget, with
  the reading under the face inside it, instead of a framed meter floating
  inside the card.
- **Panel style without screws**: the screws stay on the analog gauges and
  leave the Panel charts and controls, which no longer sit on a plate.
- **Presets use Normal density**: HUD, Terminal (were Compact), Paper and
  Accessible (were Comfortable).
- **Even spacing between widgets**: the grid's gutter is now the only space
  between two widgets. Push buttons, switches, sliders and LEDs no longer
  add their own margin, so controls placed side by side sit as close as two
  charts, and a Panel plate keeps fixed margins that don't change between
  edit and Run mode. A switch no longer drifts sideways when its cell is
  resized or jumps when its on/off text changes width. Panel's lever switch
  and fader are a little shorter, so they fit a standard row of controls.
- **Stricter layout review** (`check_layout`): it now flags any two
  neighbors whose edges almost line up, in a row or a column, and any empty
  area between widgets. See "Spacing" in `docs/LAYOUT.md`.

### Fixed

- Retro switch: the on/off cells grow to fit their texts instead of cutting
  them ("desarm...").

## [4.17.0] - 2026-11-21

### Added

- **Control styles**: buttons, switches and sliders now come in five looks,
  picked app-wide from View › Control Style (also Settings › Appearance) or
  per control in its properties. Dashboard is the original look; Engineering
  is a bench instrument (0/I rocker, ruler with ticks, recessed readout);
  Scientific is thin outlines, a checkbox and a pointer slider; Panel is a
  physical panel (arcade button, lever switch, fader, 7-segment readout);
  Retro is a phosphor terminal (`[ start ]`, off/on cells, a bar of
  blocks). Panel controls sit on a plate with screws. The push button's
  color ("Default", "Success", "Warning", "Danger") and the switch's on/off
  texts are now shown. Two new presets use them: Console (Panel) and
  Terminal (Retro); HUD now uses Retro. See `docs/CONTROL_STYLE.md`.
- **Panel and Retro chart styles**, matching the control styles. Panel
  turns the plot into an oscilloscope screen (dark, 10 x 8 graticule,
  glowing traces) and puts screws in the corners; Retro draws everything in
  the accent color with a dotted grid and bars made of cells. The Console
  and Terminal presets use them.
- **New gauge shapes** (gear menu, Shape): Analog meter (dial with needle
  and red zone, in a bezel with screws), Digital display (7-segment-style,
  one per series) and LED bar (green/yellow/red segments). The empty track
  of rings and bars is lighter in every style, so the value stands out.
- **Layout advice for AI assistants**: `list_widget_types` now gives each
  widget kind's layout hints (min/ideal/max size in pixels and cells, aspect
  range, whether it may sit on another widget and where another may sit on
  it), and the new `check_layout` tool reviews the active dashboard: widgets
  too small or past their maximum, wrong aspect, overlaps that hide data,
  controls that almost line up, widgets past the canvas. Each issue comes
  with a suggested layout. See `docs/LAYOUT.md`.
- **Controls over charts**: a push button, switch, slider or LED can sit on
  a chart or gauge's free corner without a box around it, since controls
  without a plate are now transparent in Run mode. Push buttons stop
  growing at 224x64 px and stay centered in a larger cell.
- **LED widget**: an indicator lamp bound to a telemetry field. It lights
  while the value is non-zero, zero, above or below a threshold, in a color
  of your choice, or shows the field as an RGB color (0xRRGGBB). It can
  blink and show a text for each state, and it follows the control style.
  For AI assistants: widget type `led`.
- **Scenes follow the theme**: the Furuta pendulum and the line follower
  draw in the palette's colors (light lines on a dark theme, amber on
  Terminal, the old black on white on a light one) instead of always on a
  white page, and redraw when the theme changes. The Furuta backdrop (sky,
  floor, shadows) follows too.
- **Delete notifications automatically**: each notification can go a set
  time after it arrived. The bell panel's menu has Never, 10 s, 30 s, 1 min
  and 5 min; Settings › Diagnostics takes any number of seconds (up to a
  day). Off by default. The unread count drops with what is deleted. For
  AI assistants: the `notificationAutoDeleteSeconds` setting.

### Fixed

- CI: the macOS release job retries `hdiutil` when it fails with "Resource
  busy" (it stopped v4.16.0's first release run).

### Internal

- `tools/chart_preview --render-project <file.tvproj> <dir> [preset]`
  renders every workspace of a saved project to PNG with synthetic data, in
  any built-in appearance preset, and prints each workspace's layout review.
  The `--snapshot` sheets now include every chart and control style, the new
  gauge shapes and a full dashboard with controls and LEDs, laid out after
  `docs/LAYOUT.md`.

## [4.16.0] - 2026-11-21

### Added

- **MCP: the rest of the app for AI assistants** (16 new tools, see
  `docs/MCP.md`). `ota_reboot_to_app` takes a device out of the TraceKit
  recovery without flashing (the OTA page's "To app"). The TraceKit panel:
  `tracekit_get_settings` / `tracekit_set_settings` / `tracekit_reset_setting`
  (built from what the device declares), `tracekit_wifi_list` / `_add` /
  `_remove` (the Wi-Fi password goes to the device only, never to the
  terminal or log) and `tracekit_action` (set the clock, status, keep awake,
  reboot, recovery, USB bootloader, factory reset). The gallery's Rename and
  Export (`rename_gallery_dashboard`, `export_gallery_dashboard`),
  `clear_recent_projects`, `clear_manifest_cache`, `check_for_updates`,
  `export_btp_traffic` and `set_btp_monitor_paused` (the BTP monitor's
  Export and Pause) and `open_log_file` (File > Open Log Offline). Removing a
  network, a factory reset and writing over an existing file ask the user.
- **Allow an AI assistant everything without asking**: Settings >
  Connections > AI assistants has "Allow everything without asking", and
  each confirmation has a "Yes to All" button that ticks it. Hardware
  access, deletions, firmware uploads and overwriting files then go through
  without a dialog. The assistant can't turn it on itself.
- **Notification bell**: a bell at the right of the status bar (next to the
  options button on a phone) with a count of unread notifications, in the
  colour of the worst of them.
  - It opens a **notification panel** that lists every notification of the
    session as cards. You can filter it by severity, dismiss one card with
    its X, or clear them all.
  - The panel docks to any edge or floats, like the Layers/Properties
    panels.
  - **Pinned**, the panel stays open, including across restarts. A pinned
    panel either floats over the dashboard or sits beside it, shrinking
    the dashboard so nothing is hidden under it.
  - Unpinned, it closes on a click elsewhere.
- **Pop-up modes**: notifications no longer have to cover the dashboard.
  - *Only the bell* is the new default: notifications go behind the bell,
    and only errors still pop up (this can be switched off too).
  - *Every notification* is the old behaviour.
  - Set it in the panel's menu or in Settings › Diagnostics.
  - A pop-up card now has an X, and clicking it opens the panel.
- The robots' LOG records (Info, Warn, Error) now land in the notification
  history too.
- MCP: `clear_notifications`; `read_notifications` reports the unread
  count; `open_view` takes `notification_panel`. The pop-up and pin settings
  are readable and writable through the settings tools.

### Changed

- **Every dialog now shares the TraceKit panel's look**:
  - a header with title, description and status badge;
  - a side list of pages with Lucide icons (Settings included);
  - cards, and one footer with the standard buttons on the right.
  - Main actions are filled in the accent colour, and destructive ones
    (delete, erase, factory reset) in the danger colour.
  - Dialog corners now follow the frame style (Square and Chamfered make
    them square too).
  - The TraceKit panel opens inside the app on phones like the other
    dialogs, and Settings has a Close button.
  - Text areas, trees and progress bars get the theme's frame instead of
    the native look.

  For contributors: the parts are in `lib/theme/dialogchrome.h`, and
  `CONTRIBUTING.md` ("Dialogs") says how to build a new dialog with them.

### Fixed

- **TraceView could crash on a robot's terminal reply** (typing `BTP` in
  the terminal did it): since 4.11.0 the terminal moved its cursor while a
  chunk of output was still being written, before the text layout had
  caught up. The cursor now moves once the chunk is written.
- **A command answered "no result within 5 s" at once and its real result
  was lost**: the node keeps its last command outcome until the next one,
  and its local id is a slot that a later command reuses -- an old timeout
  for that slot settled the new command within milliseconds. Now a tick
  only reports a timeout for a command that has been out for about 5 s, and
  a result counts only when it has just been received.
- **Garbled text from robots**: a robot's shell and ESP-IDF colour their
  output with ANSI sequences, and command results reached the status bar,
  the notification history, the TraceKit panel and robot log cards (and an
  AI assistant's log) with them, as garbage such as `[33m`. They are plain
  text now; the serial terminal and the robot log still show the colours.
- CI: the AI assistant relay tests failed on macOS (the test socket name
  was longer than a macOS socket path allows), and the iOS build failed on
  `QProcess`, which iOS does not have.

## [4.15.1] - 2026-11-21

### Fixed

- **Removing a Wi-Fi network in the TraceKit panel could take all of the
  device's networks**: `btp -wifi_remove` goes by name, so with the same
  name listed twice, removing one removed both -- and with nothing left, a
  device that only talks over Wi-Fi came back after its next reboot on no
  network at all. Remove now asks first, says how many entries with that
  name go, and warns when it is the last network; "Reboot to use them"
  warns too when the list is empty. (TraceKit itself no longer writes a
  second entry for a name already in the file: adding it again replaces
  its password.)
- The Wi-Fi page of the TraceKit panel has a **Reload** button.

## [4.15.0] - 2026-11-21

### Added

- **Compressed firmware uploads**: when the TraceKit recovery lists
  `"deflate"` in its `/status` `encodings`, the image goes as a zlib stream
  (`X-OTA-Encoding: deflate`, `X-OTA-Size`), about a third less to send.
  The hash and the signature stay over the image itself. Older recoveries
  get the image as before.
- **Firmware page in the TraceKit panel**: the OTA flow for that one device
  -- what is installed, a `.bin` to drop or pick (its project, version and
  chip read from the image and checked against the device), and one
  Install that restarts it into the recovery, sends and starts the new
  firmware, with the three steps and their progress. The panel itself now
  has a header (name, firmware, connection) and a side list of pages; the
  Firmware page works while the device is disconnected.
- **TraceKit panel**: a TraceKit device's card has a tools icon (next to
  the script icon) that opens its settings, Wi-Fi networks and actions.
  The settings editor is built from what the device declares (`cfg -json`:
  type, range, unit, help), so every device shows its own; Apply sends
  `cfg -set`. Wi-Fi lists the known networks (names only) and adds or
  removes them. Actions: set the clock, status, keep awake, reboot,
  recovery, USB bootloader, factory reset.
- A TraceKit device's clock is set from this computer on every connection
  (`btp -time_sync`), unless it already has the time from SNTP.
- `Backend::runCommand()`: a command whose output comes back to the caller
  instead of the log panel.

### Fixed

- **`.local` names are found on PCs with a VPN**: the mDNS query went out of
  the interface with the lowest route metric only, which with Tailscale,
  ZeroTier or Hyper-V installed is that adapter, where no robot answers --
  so a TCP device or an OTA address named `<robot>.local` was "not found on
  the network" while the robot sat on the Wi-Fi. The query now goes out of
  every up, multicast-capable interface, and is repeated twice within its
  3 s (multicast over Wi-Fi drops packets).
- Em dashes in the OTA tab and the reboot mark of TraceKit settings showed
  as boxes: UTF-8 bytes escaped inside `QStringLiteral`, which takes each
  `\xNN` as one character.
- A device whose password is wrong or missing no longer looks connected:
  the HELLO passes in the clear, but every sealed message after it was
  dropped in silence, so the card showed a green dot (and the session
  later timed out, looking like random disconnects). Now the card turns
  red with "wrong password: can't read the device" and the status bar
  says whether no password is set or it does not match
  (`Backend::keyRejected`, `Device::keyRejected`).
- Information on a device card that comes from the manifest cache is
  always marked "saved from the last connection", also while a session
  is up; it used to read as the device's current state (an old firmware
  version shown as if it were running).

### Changed

- **OTA tab speaks the TraceKit recovery only** (the bally_OS OTAUpdater
  protocol is gone). Uploads and "To app" are signed with HMAC-SHA256 over
  a fresh nonce with key E, derived from the device's own password: there
  is no separate OTA password any more (`Device::otaPassword` and
  `cacheOtaPassword` were removed). **Upload…** on a device that is
  running its application and connected sends `btp -recovery` first and
  uploads when the recovery answers. The address is found by itself (the
  device's `ota_endpoint`, or its TCP host); the table shows the state, the
  application and recovery versions, and why the device is in the
  recovery. Images that are not ESP application images, or larger than the
  partition, are refused before sending.
- **AI assistants setup covers every Claude on the computer**: Settings >
  Connections > AI assistants now shows two registrations, each with a Copy
  button and a note under it. The Claude Code command adds `--scope user`,
  so the terminal, the VS Code extension and the desktop app's Code tab all
  see TraceView from any folder (it used to register for the current folder
  only); the Claude desktop app's chat gets the `claude_desktop_config.json`
  entry, built from this computer's TraceView path.

## [4.14.0] - 2026-11-15

### Changed

- Self-update downloads first and asks after: when a new version is found
  the installer/APK is fetched and checksum-verified in the background, and
  the dialog only appears once it's ready, with **Install Now** installing
  straight away (no wait after clicking, which was noticeable on a phone).
  A download kept from an earlier "Later" is reused if its hash still
  matches, and older downloaded versions are deleted. If the background
  download fails, the old ask-first dialog is shown instead.

## [4.13.0] - 2026-11-15

### Added

- Grid precision per workspace: with the padlock open, a **1×/2×/4×**
  button next to the canvas controls splits each grid cell into 2 or 4
  snap lines for finer placement. Only whole multiples are offered, and
  switching asks first and never moves a widget; a widget only lines up
  with the new grid once you drag or resize it. Saved in the project
  (existing workspaces open at 1×). The MCP server gets
  `set_grid_precision`, and `get_workspace` reports it.
- Status messages show as small translucent cards stacked over the
  dashboard's bottom-right corner (they fade in, stay for their timeout
  and fade out; a repeat refreshes the newest card with a count) instead
  of text in the status row, which grew with each long message and pushed
  the row's widgets around. The robot's own warnings and errors from its
  log show as cards too.

### Changed

- Chart value read-outs (the hover balloon and the inset legend with
  values) put the values in their own left-aligned column, with room kept
  for the minus sign, so a value crossing zero no longer shifts its digits
  or resizes the box.

### Fixed

- Buttons, switches and sliders now reach a robot on its own serial port:
  they send a COMMAND request, as on TCP, BLE and hub channels, instead of
  typing into the terminal. No command could leave before on any link —
  the request didn't fit the 16-byte buffer it was encoded in (now 600).
- A command sent while another is still running (a stop pressed during a
  homing) goes out instead of being dropped: up to 4 can be outstanding.
- A command's result goes to the device's log panel, not its terminal,
  where it landed in the middle of the robot's prompt and garbled what was
  being typed.
- A command that timed out or failed showed two cards with almost the
  same text; it shows one.

## [4.12.0] - 2026-11-14

### Added

- Furuta pendulum scene: **Background** and **Shadows** toggles in its
  settings. Turned off, the machine is drawn on plain white with no
  shadows under the base and the mass. Both are on by default, so existing
  projects look the same.

### Changed

- Furuta pendulum scene: the machine is centred in the widget. The view
  used to centre the reach of every pose, which left the pendulum at rest
  (hanging) well below the middle.
- Picking a value in a chart's **Info row values** (min, max, p-p, mean…)
  now turns the info row on. With the row off the pick showed nothing,
  which looked like the statistics were broken.
- Line charts with several Y axes put zero on the same height on every
  axis that shows it, so two lines sitting at 0 are no longer drawn at
  different heights.

### Fixed

- Edit shortcuts (undo/redo, copy/paste, ordering, grouping, add/remove)
  work whether the layers panel is hidden, docked or floating as its own
  window.
- Android: the on-screen keyboard no longer flickers on Backspace after
  leaving a password field. Qt kept reporting the keyboard as hidden while
  it was still on screen, so the earlier fix stopped applying.

## [4.11.2] - 2026-11-14

### Fixed

- Buttons, switches and sliders send their commands to serial devices
  again. The command was written raw to the serial port, where the BTP
  session discarded it; it now goes through the device's terminal, exactly
  as if typed in the serial monitor.

## [4.11.1] - 2026-11-13

### Fixed

- Android: the on-screen keyboard no longer drops and slides back up every
  time a character is deleted. Qt's text fields asked for the keyboard
  again on each key release, which replayed the whole "open keyboard"
  sequence; keyboards that send Backspace as a real key (seen on Xiaomi
  phones) hit that on every delete.
- Windows: leaving fullscreen with a maximized window no longer shows the
  window small for a moment before it fills the screen again.

## [4.11.0] - 2026-11-13

### Added

- Closing TraceView, opening another project (Open, the recent list or the
  gallery) or starting a new one now asks **Save / Discard / Cancel** when
  the current project has unsaved changes, instead of dropping them
  silently. Switching workspaces or a device's catalog arriving does not
  count as a change. Projects saved or opened by an AI assistant never ask.

### Changed

- Line charts with a long history stay fast: when there are more samples
  than pixels, each pixel column draws only its first, lowest, highest and
  last sample, so the line looks the same. A 60 s axis at 1 kHz on a
  phone-width chart went from over a second per frame to a few
  milliseconds.
- Gauges and bars animate at the render profile's frame rate instead of a
  fixed 60 Hz, and the chart info row no longer sorts the whole history
  every frame (the median is only computed when shown).
- Changing an appearance option (data colours, density, card header,
  canvas, motion) or applying a preset no longer restyles every widget of
  the app when the style sheet itself did not change.
- Less work per sample and per frame: settings are no longer re-read from
  disk on every paint or serial read, devices without a script cost
  nothing per sample, serial ports are listed once per second instead of
  once per device, the hidden Subscriptions view is not rebuilt on every
  status, the BTP monitor stays responsive with a full log, text boards
  draw images in one pass and the serial terminal lays out a burst of
  lines once.
- Updates are written to disk while they download instead of being held
  in memory, and only kept once their checksum matches.

### Fixed

- With a device's settings dialog open, a connection that dropped and came
  back could start reconnecting with the old settings while you were still
  editing them.
- Unplugging a USB HID device in the middle of a write could crash
  TraceView.
- AI assistant requests could be lost or run out of order while TraceView
  was asking you to confirm one of them.
- Unsubscribe requests whose reply was lost were kept for the whole
  session.

## [4.10.1] - 2026-11-13

### Fixed

- The release build did not start on macOS (GitHub retired the macOS 14
  runners), so 4.10.0 was never published. This release carries the same
  changes.

## [4.10.0] - 2026-11-13

### Added

- **Scene** widget: an animated drawing of a physical system, fed by the
  telemetry of your devices. Two scenes come built in: the **Furuta
  pendulum**, which only needs `theta1` and `theta2` and binds them by name
  from whichever topic reports them, drawn over a soft sky and a lit floor
  with the parts' shadows; and the **line follower** (track, car, minimap and
  compass). The wheel zooms, dragging pans and a double click resets the
  view.
- **AI assistants (MCP)**: Claude and other MCP clients can drive TraceView.
  Turn on **Settings > Connections > AI assistants** and register
  `TraceView --mcp` with the client (the section shows the exact Claude Code
  command for this installation, Windows, AppImage or Flatpak, with a copy
  button). An assistant can do what the UI does, through 62 tools:
  workspaces and widgets, layouts, projects and the gallery, devices and
  their links, commands and terminal, robot logs, device scripts, OTA,
  appearance, palettes, language, settings, and the notification, app log
  and BTP traffic trails. It checks its own work with screenshots and
  telemetry reads. Its dashboard and device edits are undoable like yours.
  Anything that can't be undone asks you first, and the first time it
  touches real hardware you're asked to allow that for the session. If
  TraceView is closed, the assistant can open it. See
  [docs/MCP.md](docs/MCP.md).
- Chart editor: **+ Add all fields** adds one series for every numeric
  field of the topic that is not plotted yet, named after the field and with
  its unit and range from the device's manifest, bound by name. Fields in
  different units turn on **Automatic axis** (one Y axis per unit); fields
  sharing a unit and declaring a range get a Fixed Y range over their union.
  Array fields are skipped and fields already plotted are not added twice.
- Picking a field in a chart series or a gauge ring now fills the Unit (and
  the chart's Y range, the gauge's Min/Max) from the manifest when they are
  still empty or at their defaults; values you typed are kept.

### Changed

- Charts, gauges, text boards and audio widgets bind to their topic and
  fields by **name**, not only by numeric id. A dashboard built on one robot
  now works on another that publishes the same topics (a simulated device
  and the real one, or the widget pointed at another device), and survives a
  firmware that declares its topics in another order: the ids are re-pointed
  whenever the device's catalog arrives or changes. Projects saved with ids
  only gain the names from the device's catalog (or the manifest cache) and
  write them on the next save; a binding no catalog knows keeps its ids. The
  new `topicName`/`fieldName` keys are additive — older TraceView versions
  still read the ids.
- The Layers and Properties panels have their own fill and an outline all
  the way round, so they stand apart from the canvas on any edge or
  floating. A dragged panel now docks only when dropped right at an edge
  (12 px instead of 40), so moving a floating panel near the top no longer
  docks it, and holding **Ctrl** while dragging never docks.

### Fixed

- Fragmented messages (an audio stream's blocks, for instance) were dropped
  for seconds after two messages lost their last fragments: reassembly now
  has eight slots instead of two.

## [4.9.0] - 2026-09-28

### Added

- **Audio Analyzer** widget: plays a stream topic (blocks of samples with
  their rate and a block counter, as BTPDevice's `Topics::stream()` sends
  them) on the default audio output and shows it as a **Spectrum** or a
  **Spectrogram** ("View:" in the gear menu; switching is instant, both
  keep running). The topic, full scale and volume are in the properties;
  sound on/off, FFT size and log/linear frequency axis in the gear menu.
  Lost blocks are played as silence and counted on screen. Laid out like
  the line chart, with the same gear options (style, axis titles and
  values, hover crosshair, info row).
  - Spectrum: the live FFT with peak hold, in dBFS or linear amplitude (a
    full-scale sine is 1.0), optional filled area, Y ticks and line width.
  - Spectrogram: a scrolling time x frequency picture colored by level,
    newest on the right. History (5 to 60 s), level floor and color map
    (Inferno, Viridis, theme accent); a color scale right of the plot reads
    the colors back as dBFS.
- Line chart: two new gear options, **Show info row** (sample rate, window
  fill and span above the legend) and **Fill area under the line**. Both
  are off for existing charts; the audio widgets offer the same toggles, on
  by default. Info row numbers sit in fixed-width slots, so the row no
  longer shifts as values change.
- Line chart info row: pick what it shows from **Info row values** in the
  gear menu: sample rate, samples in window and window span, and per series
  minimum, maximum, peak to peak, peak, mean, median and RMS (one aligned
  row per series). **Range markers (A/B)** add two draggable lines; the
  statistics are then taken between them instead of over the whole window.
  The Audio Analyzer offers the values too, as statistics of the audio
  signal (levels in full-scale units, peak and RMS in dBFS), and in its
  spectrogram view the markers over its time axis.
- The Debug window shows the Audio Analyzer in both views on a synthetic
  stream (a
  sweeping chirp over a 440 Hz tone); the chat is left out of it for now.

### Changed

- An array field longer than 64 elements no longer arrives one element at a
  time: it comes whole (the new `Backend::arraySample()`), so a stream of
  audio blocks does not flood charts, the telemetry history and device
  scripts. Shorter arrays behave as before.
- Building now needs the Qt Multimedia module.

## [4.8.1] - 2026-09-27

### Fixed

- The Linux AppImage failed to build on Ubuntu 22.04 (Qt 6.2), so 4.8.0
  shipped without it.

## [4.8.0] - 2026-09-26

### Added

- Chart styles, picked for the whole app under **View → Chart Style** (or
  Settings → Appearance), with a per-chart override in each chart's header
  gear menu. **Dashboard** is the look charts had until now.
  **Engineering** draws a closed frame with inward ticks and round-number
  axes snapped to the data, in the manner of lab software. **Scientific**
  draws open left/bottom axes, outward ticks and a dotted grid, in the
  manner of a paper figure.
- New gear-menu switches: X/Y axis titles and X/Y axis values on line
  charts, Y axis title/values and bar values on bar charts, and scale
  values around the arc on gauges. The line chart's X axis can now show
  sample or time values.
- Frame styles under **View → Frame** (and Settings → Appearance): Rounded
  (as before), Square, Borderless and Chamfered. They shape every dashboard
  card, device card and control, in every palette.
- More appearance choices under **View**, all also in Settings →
  Appearance:
  - **Data colors**: keep each series' own color, or draw every chart in
    the palette's colors, MATLAB's, Tableau's, a color-blind safe set
    (Okabe-Ito) or shades of one color.
  - **Density**: compact, normal or comfortable card headers, padding and
    gaps.
  - **Card header**: filled (as before), a line under the title, or shown
    only on mouse hover.
  - **Canvas**: plain, dots, grid or a soft gradient behind the cards.
  - **Motion**: gauge needles and bars ease to new values; "Reduced" turns
    animations off.
- **Appearance presets** (TraceView, Lab, Paper, HUD, Synthwave,
  Accessible) apply a whole look at once, and the current appearance can be
  saved as your own preset.
- A workspace can keep its own appearance (**View → Workspace Appearance**).
- Custom palettes: create, edit and delete your own color palettes, with a
  live preview and a warning when text contrast is too low.
- Gauge shapes in the gear menu: ring (as before), half circle, bars, or
  just the number.
- Legend placement: outside the plot (as before), in any corner of the plot
  on a background with adjustable opacity, or hidden.
- Y axis ticks: Auto, or 3, 5, 6 or 11 labeled ticks.
- Line width for line charts, from 0.5 to 4 px.
- The gear menu stays open while options are changed. Its choices,
  including the existing last-value, grid-point, crosshair and
  interpolation options, are saved with the dashboard and can be undone.

### Changed

- **View → Theme** is now **View → Palette** (and "Palette" in Settings →
  Appearance), since it only changes colors.
- Serial Monitor and Robot Log: the Clear button moved into the widget's
  header, in the corner where charts have their settings gear, with the
  same clear icon charts use.
- The "t"/"k" tag in the corner of line charts is gone; turn on the X axis
  title instead.
- Device Settings always shows the links table (link order, baud rate, TCP
  port, addresses typed by hand); the "Advanced" toggle is gone.

## [4.7.0] - 2026-09-26

### Added

- Several ways to connect to one device: a device can have Serial, Wi-Fi
  (TCP), Bluetooth and Hub links at once. Enabled links are tried in order
  until one connects, and a link that fails moves on to the next within
  about a second.
- Connect by name: in Device Settings, type the robot's name and tick the
  links it has. Serial finds the port whose USB device reports that name,
  Wi-Fi dials `<name>.local`, Bluetooth scans for the advertised name, and
  Hub finds the robot among the connected hubs' peers. Two robots sharing a
  name are never picked automatically. Search offers the names seen over
  USB, Bluetooth and hubs; manual addresses, link order, baud rate and TCP
  port live under Advanced. Existing manual connections stay manual.
- The serial port picker shows which robot is on each port ("COM5 —
  BallyRobot") without opening it, on Windows, Linux, macOS and Android.
- Manifest cache: each device's manifest is kept between sessions, so a
  reconnect only asks whether the catalog changed. On by default, with a
  switch and a clear button under Settings → Connections.
- Charts and gauges keep updating while their workspace is not showing.
  Switching back shows them already up to date instead of empty. The topics
  they plot stay subscribed in the background, at the same rate as when
  visible.
- Device cards and the device settings dialog are no longer blank while
  the robot is disconnected: they show what the robot described on its last
  connection (from the manifest cache), marked as saved, until live data
  replaces it.

### Changed

- Rendering is smoother by default: the Medium profile (the default) now
  draws at 60 FPS (was 30). Low is 30 FPS and High 120 FPS, and a new
  Extra High profile draws at 240 FPS for fast displays.
- Device Settings is simpler: the Description field is gone, and the
  device card shows the information the device itself reports instead.
  The settings area scrolls, and Connect applies the settings without
  closing the dialog.
- New Serial links default to 5,000,000 baud (the robot's native USB port
  ignores the baud rate).
- Requires BTP 2.48.0: manifests are requested and received through
  `btp::Node`, which also owns the manifest cache.

## [4.6.10] - 2026-09-25

### Fixed

- Windows: BLE works in the installed TraceView. The installer is now built
  with MSVC; the MinGW build it came from before has no Windows Bluetooth
  backend, so scanning never found a robot.

## [4.6.9] - 2026-09-25

### Fixed

- Android: on the Xiaomi keyboard, Backspace in a text field no longer
  makes the keyboard close and reopen, when the keyboard reports
  fullscreen mode (Qt restarted the keyboard on every raw key). The
  keyboard log now records each key and whether it took this path, to
  confirm the fix on the phone.

## [4.6.8] - 2026-09-25

### Added

- Direct TCP link to the robot over Wi-Fi, now built in by default. The
  robot's host can be its mDNS name (e.g. `ballyrobot.local`): it is looked
  up again on every connection attempt, so the robot's IP changing on each
  reboot no longer matters, and it works on Windows without Bonjour.

### Fixed

- Direct TCP/BLE sessions no longer drop every 30 s while idle ("session
  watchdog: no traffic from the peer"): the keepalive is now answered by
  the robot itself.
- A robot that powers off or reboots is noticed in about 5 s instead of
  30 s on a direct link.
- After the robot reboots, charts and commands work again on their own:
  subscriptions are re-sent to the robot's new boot instead of being
  rejected.
- A device whose reconnect attempt failed without ever connecting (e.g. the
  robot still booting) no longer stops retrying for good.

## [4.6.7] - 2026-09-25

### Added

- Developer mode: a developer login is remembered across launches.
- A loading cover is shown while the startup dashboard is being built,
  instead of a blank window.

### Fixed

- Direct BLE link to the robot, end to end:
  - Scanning lists the robot even when its service UUID only arrives on a
    later advertisement or scan response.
  - Picking a scan result saves the robot's address, not the
    "Name (address)" label, which could not be dialed.
  - Several queued frames are packed into each GATT write, so fast typing
    in the terminal no longer overflows the send queue ("transport rejected
    60 bytes").
  - On Windows, BLE needs the MSVC build: the MinGW Qt kit ships no
    Bluetooth backend, and scanning there never finds anything.
- The window no longer freezes every few seconds while a device is
  retrying its connection (the channel key was re-derived on the UI thread
  on every connection-state change). This also affected the dongle/ESP-NOW
  path.
- A device no longer reconnects with its old settings while its settings
  dialog is still open.
- The window reopens at its last size, maximized on the first run.

## [4.6.6] - 2026-09-25

### Changed

- Developer mode: the keyboard diagnostics overlay also shows the Android
  side (keyboard insets, keyboard show/hide animations, focus moves), and a
  new "Copy Keyboard Log" option copies the whole trace to the clipboard.

## [4.6.5] - 2026-09-25

### Fixed

- Android: the keyboard no longer closes and reopens on every Backspace
  with keyboards (seen on Xiaomi) that briefly report themselves hidden
  while resizing their suggestion strip.

## [4.6.4] - 2026-09-25

### Added

- Developer mode: an on-screen keyboard diagnostics overlay (focus, input
  panel, keyboard geometry and key events) to chase the Android keyboard
  dropping on Backspace without adb. Temporary.

### Changed

- Requires BTP 2.46.0.

### Fixed

- Direct TCP/BLE sessions with a password now seal everything they send
  (catalog request, subscriptions, terminal input, keepalive) -- a robot on
  BTP 2.46 drops unsealed traffic -- and drop unsealed frames from the robot
  past the handshake. Clock sync is no longer sent to a robot on a direct
  session.

### Reverted

- Android: predictive text is enabled again in text fields -- turning it off
  did not stop the keyboard dropping on Backspace and hid the suggestions.

## [4.6.3] - 2026-09-24

### Added

- Chat: a settings section in the Properties panel with the user name and
  "Show my messages on the right" (on by default), which mirrors your own
  messages to the right side of the feed.

### Fixed

- Chat: the time, delivery status and attachment line no longer shrink to a
  tiny size on phones (the mobile font is pixel-sized and the old scaling
  only handled point sizes).
- Android: the keyboard no longer drops and reappears on every Backspace in
  text fields (predictive text is turned off for line/plain-text edits).
- Translations: all chat strings are translated in every language, and the
  Android USB serial messages keep their translations again (lupdate now
  scans that Android-only file too).

## [4.6.2] - 2026-09-24

### Changed

- Release CI: the Android SDK install retries up to three times when a
  download arrives corrupted, and the Linux jobs are listed last so the
  Actions graph lines up. Re-pushing a release tag updates the existing
  release's files instead of failing.

## [4.6.1] - 2026-09-24

### Changed

- Dashboard cells and chart backgrounds have half the corner rounding (6px
  instead of 12px).
- Buttons no longer change color on hover, press or when checked. A toggle
  shows its state through its icon or text, and the active workspace in the
  bottom dock is marked by an accent-tinted icon.

### Fixed

- The chat's input row is centred again when no file is attached.

## [4.6.0] - 2026-09-24

### Added

- New **Chat** widget: a message feed with the author's name on top, the
  text below and the delivery status (Sending, Sent, Not sent) at the bottom
  right. You write at the bottom and can attach one file per message (text,
  CSV, JSON, log, PNG/JPG or .bin, up to 5 MB). Messages are not sent to a
  device yet.
- The built-in example has a **Messages** workspace with the chat. Its
  line chart and two gauges now point at the Robot and the Dongle, so they
  show up in the Subscriptions tab once the devices connect.
- On a phone, tapping the serial terminal opens the keyboard.

### Changed

- The **Debug** menu (synthetic-data window) is available again, in Developer
  mode only.

## [4.5.0] - 2026-09-24

### Added

- TraceView opens with a dashboard at startup: the built-in example, or a
  dashboard from the new in-app gallery. In Developer mode, **File ▸ Add to
  Gallery** saves the current dashboard inside the app, and **File ▸ Dashboard
  Gallery** opens, renames, deletes, exports or chooses the startup dashboard.
- The built-in example has its own layout for phone, tablet and notebook
  screens.

### Changed

- The phone and tablet dashboard grids are twice as fine: 24 columns on a
  phone and 48 on a tablet. Widgets keep their size and position.

### Fixed

- Dragging or resizing a widget on a phone or tablet layout now lines it up
  with the grid. Widgets from projects made before 4.4.0 could stay between
  grid lines. Opening a project now moves them onto the nearest grid line.

## [4.4.0] - 2026-09-23

### Changed

- On phones and tablets the dashboard grid has fewer, larger cells: 12
  columns on a phone and 24 on a tablet (the notebook layout keeps 60). A new
  widget starts at full width on a phone.
- The canvas **+** button on a phone or tablet layout now adds rows below the
  existing widgets instead of stretching them taller. **−** never cuts off the
  lowest widget. Projects saved by older versions open with every widget in
  the same place.
- A phone/tablet dashboard made taller with **+** stays that tall outside
  Developer mode too. The dashboard scrolls vertically while the bottom
  workspace bar stays in place.
- On Android and iOS, lists, settings pages, dialogs and the dashboard scroll
  by dragging a finger. The dashboard turns this off while being edited, where
  a drag moves widgets.

## [4.3.1] - 2026-09-23

### Fixed

- The Android release smoke test runs on an Android 14 emulator instead of
  Android 11, whose ARM translation layer crashed on instructions the app
  uses (an emulator limitation; real arm64 phones were not affected).

## [4.3.0] - 2026-09-23

### Added

- macOS build (Apple Silicon, macOS 12+). Releases include
  `TraceView-<version>-macos-arm64.dmg`. It is not notarized, so confirm the
  first launch with right-click > **Open**. The updater downloads the new
  `.dmg` and opens it for you.
- iOS build from source for your own iPhone or iPad, built in CI but not
  released. **iOS has no serial or USB HID connection**, because Apple does
  not allow it. Use BLE, TCP or a hub channel there. See
  `docs/MACOS_IOS_BUILD.md`.

### Changed

- BLE is now built on every platform. Scanning or connecting over BLE asks
  for the Bluetooth permission first on Android 12+ (location on Android
  9–11), macOS and iOS.
- On macOS, the serial port list shows each device once (`cu.*`).
- A hub channel device now comes online when the dongle's BTP session is
  established, not as soon as its serial port opens.

### Fixed

- Hub channel devices no longer stay red while the dongle is connected. This
  happened when you added or edited a hub channel device with the dongle
  already online, clicked its status dot off and on, opened a project with
  the dongle plugged in, or reconnected the dongle.
- A hub channel device added while the dongle was already connected now
  speaks with its own stable source ID. It could start with a random one and
  never receive its robot's replies.
- A device no longer stays green after the dongle is unplugged, and it no
  longer loses the session status after the handshake.
- When the dongle resets back to console mode (`BTP/1 CONSOLE`) during a
  session, TraceView now reopens the port and handshakes again. Before, the
  port stayed open with no session until you unplugged the dongle.
- If a connect or disconnect is ever missed, the reconnect timer now corrects
  the status dot within one reconnect interval.

## [4.2.2] - 2026-09-23

### Fixed

- The Android release smoke test no longer fails on crashes logged by other
  apps on the emulator; it checks only TraceView's own process and crashes,
  and prints the exact reason when it fails.

## [4.2.1] - 2026-09-23

### Changed

- CI builds the Android APK on every push and pull request (build only; the
  Android preset has no tests).
- Releases now install and launch the signed APK on an Android emulator
  before publishing, and stop if it crashes on startup.

## [4.2.0] - 2026-09-23

### Added

- **Serial on Android over USB OTG.** Plug the dongle (or an ESP32 board with
  native USB) into the phone with an OTG adapter and pick it as a Serial
  device, as on desktop. The first connection asks for the USB permission.
  If you refuse, TraceView asks again only after the device is replugged.
  Android can also offer to open TraceView when the dongle is plugged in.
  Only CDC-ACM devices are supported. Boards with a CH340, CP210x or FTDI
  USB-serial chip are not.

## [4.1.9] - 2026-09-23

### Changed

- **About** is shorter and more technical: version, platform (OS and CPU
  architecture), where this copy was installed from (GitHub Releases
  installer/AppImage/APK, Flatpak, or a local build), Qt version,
  developer and contact e-mail, and license.
- The update prompt now asks "A new update is available. Do you want to
  update?" above the version numbers.
- In User mode the **View** menu only shows Theme, Font and Language.
  Keyboard Shortcuts, Open Log Folder and Reset Panel Positions are
  Developer-only now.

### Fixed

- The Settings category list sits at the top of the page again instead of
  floating in the middle of the screen on phones, and is tall enough for
  every category, with no scrollbar.
- Settings shows every category again in User mode. Since 4.1.6 it only
  showed the Appearance page there, and the category list was hidden, which
  on phones looked like it had disappeared.

## [4.1.8] - 2026-09-23

### Fixed

- Logging in to Developer mode after a wrong password now works. The
  wrong password used to stay in the field, hidden behind the dots, so
  whatever you typed next was added to it and the login failed again.
  After a failed attempt the field is now cleared and selected again,
  and on phones the keyboard opens again.

## [4.1.7] - 2026-09-23

### Fixed

- The Developer-mode Medium screen-size preview is now 800×1280 (was
  600×1000). The old width fell inside Small's auto-detect range, so a
  real portrait tablet showed the Small layout instead of the Medium one
  designed in the preview.

## [4.1.6] - 2026-09-23

### Changed

- Settings opens in its own window (a full page on phones) instead of a
  ribbon tab. In User mode it only shows the Appearance page (theme, font,
  language).
- The update prompt is simpler: just the new version and your version,
  with **Later** and **Update Now** side by side (also on phones). The
  release notes box and **Skip This Version** are gone.

### Fixed

- Android: after locking and unlocking the phone, the screen no longer
  stays black.
- Android: the font options (Consolas, Georgia, Verdana) now look
  different from each other. Those are Windows fonts, so each one falls
  back to a similar font that Android does have.
- Android: **Update Now** no longer shows the Linux AppImage message. It
  downloads the release APK, checks it against `SHA256SUMS.txt` and opens
  the Android installer.
- Android: restarting to apply a language or diagnostics change no longer
  closes TraceView for good. Android can't relaunch an app, so it now
  offers **Close App** (then open it again) or **Later** (the change
  applies the next time TraceView opens).
- Android: the APK is now a Release build signed with the project's own
  key, the same on every release, so new versions install over old ones.
  Earlier APKs were signed with a different throwaway key each time:
  uninstall that version once before installing this one.

## [4.1.5] - 2026-09-22

### Fixed

- The Settings **Updates** icon was redrawn as a round arrow with a proper
  arrowhead. Its tip used to be a small detached triangle, which made the
  icon look cut off. The mobile Settings sidebar is back to its original
  width, since the extra 15% from 4.1.1 wasn't the real fix.

## [4.1.4] - 2026-09-22

### Added

- Workspaces can be renamed: a pencil button next to each workspace in
  the workspace menu, or "Rename…" in the long-press menu of the mobile
  workspace dock. A name already used by another workspace gets a number
  added ("Charts 2"). Like changing the icon, it is only available while
  workspace management is enabled.

### Changed

- The built-in Subscriptions workspace now uses a satellite dish icon
  instead of the RSS icon, which looked like a Wi-Fi indicator.

## [4.1.3] - 2026-09-22

### Fixed

- Switching the language now translates the whole interface. About 370
  strings added since the Devices/OTA/Logs screens (BTP Traffic Monitor,
  Settings, developer users, Text Board, updater, TCP/BLE connection
  messages, keyboard shortcuts, workspace rename, ...) were missing from
  every translation catalog and always showed in English. All eight
  languages are complete again.
- Theme and font names in the menus now follow the chosen language. They
  were built before the translator was installed, so they stayed in
  English.
- The Text Board packet counter no longer shows Portuguese ("pacote(s)")
  in the English interface.

## [4.1.2] - 2026-09-22

### Fixed

- Android: checking for updates no longer fails with "TLS initialization
  failed". The APK now includes Qt's OpenSSL TLS plugin, without which the
  bundled OpenSSL libraries were never loaded and every HTTPS request
  failed.

## [4.1.1] - 2026-09-22

### Fixed

- On mobile, the Settings category sidebar is about 15% wider, so the
  Updates icon is no longer clipped at its edge.

## [4.1.0] - 2026-09-22

### Added

- Workspace icons: every workspace can now have its own icon, picked from
  the bundled [Lucide](https://lucide.dev) set (2,100+ icons, searchable by
  name and tag). Pick it right after creating a workspace, from the icon
  beside each workspace in the switcher menu, or by long-pressing its button
  on mobile. The choice is saved in the project file.
- On mobile (and in the Developer-mode Phone/Tablet preview) the bottom bar
  is now a taller workspace dock: one icon button per workspace,
  spaced evenly and centered. Tap to switch; long-press shows the
  workspace's name and, in Developer mode, Change Icon/Delete; a **+**
  button creates a workspace. The fullscreen button and the status text no
  longer take room there (messages are still in **Notifications**), and the
  screen-size selector moves up next to the ⋮ options button.
- User mode: the TraceView wordmark now sits in the top-right corner, its
  signal lines running in from the right edge of the window. The middle
  line follows the border between the top bar and the dashboard. The mark
  lets clicks through to anything under it and follows the light/dark
  theme.
- Developer/User access mode: the app now always starts in a restricted User
  mode, unlockable via a new **Access** menu login (username/password
  against locally registered accounts, managed from the same menu). A
  default account is seeded on first run (no first-run setup step); its
  username and password come from the `TRACEVIEW_DEFAULT_ADMIN_USER` and
  `TRACEVIEW_DEFAULT_ADMIN_PASSWORD` CMake options rather than from the
  source, so a deployment sets its own at configure time and the tracked
  source carries no credential. While the password is still the shipped
  default, the Access menu says so. This is an operator gate, not a security
  boundary — change the password or add other accounts via Manage Users.
  In User mode the Devices tab, the dashboard edit-mode lock, the
  Layers/Properties panel toggle, and workspace creation/deletion are
  hidden; switching between existing workspaces, themes and language stays
  available. Developer accounts persist across restarts; the logged-in
  session itself does not.
- Per-screen-size dashboard layouts: each dashboard item now stores an
  independent position/size for three breakpoints (Phone/Tablet/Notebook)
  instead of one shared layout, selected manually via a new screen-size
  button (Developer mode only, a menu-bar corner widget so it's reachable
  from any tab, not just Dashboard). Picking Phone or Tablet previews the
  arrangement in a device-shaped viewport inside the window, dimming the
  surround, rather than resizing the TraceView window itself — so the
  preview behaves the same on every platform, including ones with no
  resizable window at all, and never disturbs your window arrangement. In
  User mode there is no frame and the breakpoint follows the dashboard's own
  available width automatically, with a dead band around each threshold so
  dragging a window edge across one settles instead of flickering. A +/−
  pair on the Dashboard tab's own toolbar, next to the edit-mode lock
  (hidden on Notebook and whenever that lock is closed), lets a Phone/Tablet
  layout grow taller than one screenful a step at a time, scrolling instead
  of being squeezed to fit; off by default, and persisted per breakpoint
  alongside its layout. Projects saved before this feature keep the same
  layout on all three sizes until customized.
- A "More options" button (⋮, status bar) mirrors the File/View/Access
  menus as a plain widget, independent of the menu bar's own platform-
  specific rendering. Shown on platforms where the menu bar isn't a
  dependable route to those menus — a property of the platform, not of
  which dashboard layout happens to be showing.

### Changed

- Notification History is now a top-level **Notifications** entry next to
  File/View/Access/Settings (also in the ⋮ options menu), replacing the ≡
  button in the bottom status row and the View > Notification History item.
  Ctrl+Shift+H still opens it, even with the menu bar hidden.
- The empty device-status label now reads just "No devices configured",
  dropping the "— add one in the Devices tab." hint (a tab User mode
  doesn't even show).

### Fixed

- Scrollbars are now thin rounded pills on a transparent track (subtle at
  rest, brighter on hover, accent-colored while dragged) instead of square
  blocks with arrow buttons. A `//` comment inside the app stylesheet —
  QSS only understands `/* */` — was silently discarding every theme rule
  after it (scrollbars, buttons, checkboxes, lists…), which is why styling
  changes in that part of the theme had no effect.
- Dialogs on Android (About, Donate, login, device settings, confirmations,
  messages…) no longer open as bare, undecorated windows with arbitrary
  size and position and no way to close them but their own buttons. On
  Android — and in the desktop Phone/Tablet preview, so it can be checked
  without a phone — they now open inside the app: short dialogs as a card
  centered over a dimmed backdrop, fitted to the screen's width with no
  scrollbar (text wraps, button rows stack, the Pix QR code scales down),
  and large ones (device settings, shortcuts, user management, block
  scripts, notification history) as a full-screen page with a back arrow.
  Android's Back key closes the topmost dialog instead of the app. Desktop
  dialogs are unchanged.
- User mode is now properly locked down: the **File** menu (projects,
  offline logs, OTA, BTP monitor) is hidden and its shortcuts disabled
  outside Developer mode, including while "View as user" is on. Leaving
  Developer mode (logging out or turning on "View as user") now closes
  every tab besides Dashboard/Devices (offline logs, OTA Update, BTP
  Traffic, Settings), instead of leaving them open behind the hidden tab
  bar.
- In User mode (and fullscreen) the device-status bar now sits flush
  against the top of the screen/menu bar. The small gap kept above the tab
  strip used to stay behind once the strip was hidden, showing as a thin
  band of background color — most visible on mobile.
- Developer mode: the Small/Medium/Large screen size no longer changes on
  its own when switching, creating or deleting a workspace. It now stays on
  whatever was picked until the screen-size button is clicked again or
  Developer mode is left. Opening or creating a project always starts on
  the size this device's own screen calls for.
- Mobile: the "Settings" title, the large number on a single-value
  dashboard widget and the back arrow on full-screen dialogs now come out
  larger than the surrounding text, as on desktop. On Android the title
  and the number were showing up tiny, and the back arrow wasn't getting
  any larger than normal text.

## [3.3.19] - 2026-09-20

### Fixed

- Hub devices could keep a red status dot while telemetry continued arriving
  after the hub connected or reconnected. Reattaching children during a parent
  connection notification now preserves their connection-state transitions.
- The device status bar now refreshes after connection and peer-presence state
  changes, so its indicators reflect the updated state.

## [3.3.18] - 2026-09-19

### Fixed

- Automatic update checks now run on every launch when enabled, five seconds
  after startup. Removed the 24-hour interval that previously prevented a new
  check after a recent successful one. Skipped versions remain hidden during
  automatic checks.

## [3.3.17] - 2026-09-19

### Fixed

- Ribbon, settings and dashboard icons looked blurry on any display scaled
  above 100% (the Windows default). `iconutils::tintedPixmap` rasterized each
  SVG at the exact device-independent icon size (16-18px), so Qt then
  upscaled that single low-res bitmap to fill the larger physical button area
  on HiDPI screens, softening every edge. It now renders at 4x that size and
  tags the pixmap with a matching device pixel ratio, giving Qt native
  resolution to draw from instead of stretching a small bitmap.
- Six ribbon icons (arrows, plus/minus, fullscreen) used a heavier
  `stroke-width="2"` than the rest of the set (1.4-1.6), making them read as
  disproportionately bold and harder to tell apart from one another at a
  glance. Normalized them to 1.5 to match the rest of the icon set.

## [3.3.16] - 2026-09-19

### Fixed

- `flatpak install` fetched the signed summary fine but then failed pulling
  the app commit itself: "GPG verification enabled, but no signatures
  found". `flatpak build-update-repo --gpg-sign` only signs the summary
  file; the commits it lists are signed separately when `flatpak-builder`
  exports them into the repo, which never received `--gpg-sign`. Pass the
  same GPG args to the `flatpak-builder --repo=flatpak-repo` build step.

## [3.3.15] - 2026-09-19

### Fixed

- With `secrets: inherit` finally in place, the publish job reached static
  delta generation for the first time since v3.3.1 and hit
  `error: Listing refs: opendir(refs/remotes): No such file or directory`.
  The gh-pages-restore step copies the previously published ostree repo with
  `cp -a`, but git never stored `refs/mirrors`/`refs/remotes` because they
  were empty directories -- `flatpak build-update-repo --generate-static-deltas`
  expects them to exist alongside `refs/heads`. Recreate both after the
  restore copy.

## [3.3.14] - 2026-09-19

### Fixed

- The `linux-flatpak` job in the release workflow calls `flatpak.yml` as a
  reusable workflow (`workflow_call`) but never declared `secrets: inherit`,
  so `TRACEVIEW_FLATPAK_GPG_PRIVATE_KEY` reached the job as an empty string
  regardless of how the secret was configured -- `gpg --import` failed with
  "no valid OpenPGP data found" on every attempt. The rotated key from 3.3.13
  was never actually broken. Added `secrets: inherit` to the caller job.

## [3.3.13] - 2026-09-19

### Fixed

- The Flatpak signing key added in 3.3.12 never reached the CI job -- the
  `TRACEVIEW_FLATPAK_GPG_PRIVATE_KEY` secret was empty or misnamed, so
  `gpg --import` failed with "no valid OpenPGP data found" and the publish
  job never signed the repository. Rotated to a fresh signing key (the
  previous private key was already discarded and could not be recovered)
  and re-embedded the new public key in `TraceView.flatpakref` and
  `traceview.flatpakrepo`.

## [3.3.12] - 2026-09-19

### Fixed

- The published Flatpak repository was never GPG-signed
  (`flatpak build-update-repo` ran without `--gpg-sign`), but
  `TraceView.flatpakref`/`traceview.flatpakrepo` had no `GPGKey=`, so
  `flatpak remote-add` defaulted to requiring a verified summary that could
  never exist -- `flatpak install` failed with "GPG verification enabled,
  but no summary found" even though the repository itself was reachable.
  The release workflow now signs the repository with a dedicated key
  (`TRACEVIEW_FLATPAK_GPG_PRIVATE_KEY` secret) when publishing, and the ref
  files embed the matching public key.

## [3.3.11] - 2026-09-19

### Fixed

- The release workflow's `publish` job never checked out the repository, so
  it failed copying `packaging/flatpak/TraceView.flatpakref` and the other
  Flatpak Pages files it needs -- a pre-existing gap that only surfaced now
  that the Flatpak job upstream of it finally succeeds again. Added the
  missing checkout step.

## [3.3.10] - 2026-09-19

### Fixed

- Reverted the Linux Flatpak release workflow's attempt to self-host the KDE
  runtime mirror on GitHub Pages: it never reliably cleared CI (ostree ref
  resolution kept failing, then a direct Flathub pull got blocked with an
  HTTP 403). The Flatpak build depends on Flathub for `org.kde.Platform`
  again, as before; the application itself remains fully self-hosted on
  TraceView's own GitHub Pages Flatpak repository.
- `CMakeLists.txt`'s project version had drifted out of sync with the last
  several release tags (stuck at `3.3.0` through tags `v3.3.1`–`v3.3.9`),
  which `UpdateChecker` relies on matching exactly; bumped it back in step
  with the tag this version is released under.

## [3.3.0] - 2026-09-17

### Added

- Linux Flatpak packaging with the KDE runtime, pinned offline build dependencies,
  application metadata, and CI bundle/smoke jobs alongside the existing AppImage.
- Flatpak-managed updates: the Flatpak build disables the GitHub self-updater
  and directs users to their software manager or `flatpak update`.
- The official Flatpak channel is now a project-owned repository published to
  GitHub Pages, with `.flatpakref` and `.flatpakrepo` installation links.

## [3.2.9] - 2026-09-17

### Fixed

- Release packaging on Ubuntu 22.04 now uses the correct runner-specific Qt
  and system dependency setup, avoiding mismatches between the 22.04 build
  host and the newer 24.04 assumptions in the appimage workflow.

## [3.2.8] - 2026-09-17

### Changed

- Added the Qt SVG development package to the release and build jobs so the
  app's vector icon resources are available during CI validation and final
  package creation.

## [3.2.7] - 2026-09-17

### Changed

- Switched the app's ribbon and settings glyphs to SVG assets, and defaulted
  the Linux AppImage runtime to the XCB platform plugin for more reliable
  desktop startup behavior.

## [3.2.6] - 2026-09-17

### Fixed

- Corrected the project version metadata for the 3.2.6 release so the
  packaged build and version checks line up with the tagged release.

## [3.2.5] - 2026-09-17

### Fixed

- Polished the chart and control configuration editors plus the device
  configuration dialog so dashboard editing and per-device settings remain
  consistent during release validation.

## [3.2.4] - 2026-09-17

### Added

- Added a Windows installer smoke test to the release workflow, and tightened
  the Ubuntu 22.04 packaging checks so package validation covers the supported
  Linux runner more reliably.

## [3.2.3] - 2026-09-17

### Changed

- Updated the release workflow to the newer Qt package version used by the
  packaging and build environment.

## [3.2.2] - 2026-09-17

### Fixed

- Release CI's Linux package job failed to configure: OpenGL dev headers
  were missing (`libgl1-mesa-dev`), and `find_package(Qt6 ... LinguistTools)`
  hard-failed because Debian/Ubuntu's `qt6-l10n-tools` package never ships
  the `lprodump` tool that `Qt6LinguistToolsTargets.cmake` unconditionally
  checks for. Added `libgl1-mesa-dev` and a CI-only symlink stub for
  `lprodump` (unused by this project, no `.pro` files).

## [3.2.1] - 2026-09-17

### Fixed

- Release CI's Linux package job installed `qt6-serialport-dev`, which
  doesn't exist on the `ubuntu-22.04` runner (only from `noble`/24.04
  onward); switched to `libqt6serialport6-dev`, the correct package on
  jammy.

## [3.2.0] - 2026-09-17

### Changed

- Linux packaging migrated from a manually-bundled `.tar.gz` (CPack TGZ +
  `scripts/collect_linux_deps.sh`) to an `.AppImage` built with
  `scripts/build_linux_appimage.sh` and linuxdeploy/linuxdeploy-plugin-qt.
- The self-updater's Linux install step now replaces the running AppImage
  in place (verify checksum, atomic swap, relaunch) instead of extracting
  a tarball over the install directory. Automatic installation requires
  running as an AppImage from a writable location; other cases are sent
  to the release page to download the AppImage manually. Older `.tar.gz`
  installations need a one-time manual migration to the AppImage.

## [3.1.3] - 2026-09-16

### Fixed

- A floating Layers/Properties panel didn't move along with the main
  window while it was being dragged (including onto a different
  monitor) -- it's a separate top-level window, and nothing was
  repositioning it. 3.1.2 only anchored a floating panel's saved
  position across restarts; it stays anchored to the window through a
  live drag now too.

## [3.1.2] - 2026-09-15

### Added

- "Reset Panel Positions" (View menu): puts the Layers and Properties
  panels back at their default dock edge and thickness, for one dragged
  somewhere unreachable (e.g. off every screen).

### Fixed

- A floating Layers/Properties panel's saved position was raw screen
  coordinates, so a monitor layout change (a second monitor added or
  removed, resolution change, etc.) could open it off-screen or on the
  wrong monitor. Position is now stored relative to the main window
  instead, so it stays anchored to TraceView regardless of monitor setup.

## [3.1.1] - 2026-09-15

### Fixed

- `formatHexId()` uppercased the `0x` prefix along with the hex digits
  (`"0X11223344"` instead of `"0x11223344"`), affecting the Robot Log
  widget's Source ID/Boot ID columns and the sourceId/topicId fields in
  the chart, gauge and text board config editors.

## [3.1.0] - 2026-09-15

### Added

- Robot Log widget (`robot_log`): a read-only "serial monitor" for one or
  more robots' LOG channels, with the same tab-per-device strip as Serial
  Monitor. Rows show Timestamp/Severity/Source ID/Boot ID/Sequence/Message,
  colored by severity, bounded to a fixed history so a long-running session
  doesn't grow without limit.

## [3.0.0] - 2026-09-14

### Added

- Unified the Layout and Run workspace tabs into the Dashboard tab.
- Added a Dashboard editing toggle to enable or disable chart layout and
  configuration changes.

c## [2.9.1] - 2026-09-13

### Fixed

- Pressing Tab in the serial terminal to trigger the dongle shell's
  autocomplete moved keyboard focus to the next widget instead of sending
  the keystroke -- `QPlainTextEdit::focusNextPrevChild()` only blocks Qt's
  default Tab-focus-change while the widget is editable, and this terminal
  is read-only by design. `SerialTerminalWidget` now overrides
  `focusNextPrevChild()` to keep Tab/Shift+Tab as terminal input.

## [2.9.0] - 2026-09-13

### Added

- Chart widgets can group their series into multiple Y axes automatically,
  by unit -- an "Automatic axis" toggle in the chart's config editor groups
  series by the unit their bound field reports, stacks one auto-ranged axis
  per distinct unit to the left of the plot (each with its own vertical
  ruler and min/mid/max ticks), and colors each axis's labels to match the
  series it scales. Off by default, so existing dashboards are unaffected.
- A chart series' Y-axis range now prefers the bound field's own declared
  range (from the device's manifest, when it reports one) over guessing
  from buffered samples -- in both the single shared axis and the new
  per-unit automatic axes above. Requires a device on BTP manifest format
  version 3 or newer; falls back to the existing auto-range behavior
  otherwise.

## [2.8.2] - 2026-09-13

### Fixed

- A subscription pinned above its topic's source-granted max (or below its
  min) re-posted the "limited to X Hz (requested Y Hz)" notification on
  every lease renewal -- every ~7.5 s by default -- for as long as it
  stayed open, instead of once when that fact first became true. Both the
  status bar toast and the Notification History entry now fire only when
  the granted rate actually changes.

## [2.8.1] - 2026-09-13

### Fixed

- A rate-limited or rejected SUBSCRIBE already logged to Notification
  History (View > Notification History) by raw "0x.../0x..." id pair.
  Resolved against the telemetry catalog instead, so the entry reads
  "robot.sensors limited to 50 Hz (requested 200 Hz)" once that topic's
  schema has arrived.

## [2.8.0] - 2026-09-13

### Added

- A "Telemetry subscribe rate" override in Settings > Dashboard: when
  enabled, one rate replaces every widget's own requested rate (chart/text
  board sample time, the gauge's fixed 5 Hz), so the whole dashboard's
  subscribe load can be tuned from a single control instead of each
  widget's config editor. Each topic's own max/min rate on the source
  still applies on top of it.

### Fixed

- The status bar's per-topic summary appended "(limited, asked X Hz)" next
  to every rate-limited topic, which added noise without being actionable
  from that view. Removed; the effective rate alone is shown there now.

## [2.7.1] - 2026-09-13

### Fixed

- Line and bar chart labels (Y-axis min/mid/max, the legend's last-value
  row, grid-point markers, the hover tooltip, and bar values) formatted
  numbers with a variable number of significant digits, so the axis gutter
  and tooltip balloon visibly resized frame to frame as a value's fractional
  digits changed. Added a Decimals setting to the chart properties panel's
  Y Axis section (same 0-6 range the gauge widget's own Decimals field
  already used) so every one of those labels renders at a fixed width
  instead.

## [2.7.0] - 2026-09-13

### Added

- A file-backed diagnostic log: one file per session under the user's
  profile directory (falling back to the system temp directory if that's
  unwritable), covering serial/USB-HID open, close and error events, every
  connection retry, and every status-bar message. Reachable via
  Settings > Diagnostics or the View menu's "Open Log Folder". Raw serial
  byte dumps are an opt-in toggle there, off by default so a high-rate
  device doesn't fill the file fast.

### Fixed

- A serial or USB-HID connection that failed to open (e.g. `Permission
  denied` on Linux when the user isn't in the `dialout`/`uucp` group) left
  the Connect action looking like a no-op, with no error shown anywhere.
  `Transport::errorOccurred` is now surfaced through to the status bar like
  every other connection event.
- A subscription whose SUBSCRIBE or SUBSCRIBE_RESULT was lost over a lossy
  link (e.g. ESP-NOW near a robot's motors) could stay wedged "pending"
  indefinitely with no self-heal. It now retries once the round-trip
  budget elapses.

## [2.6.2] - 2026-09-12

### Fixed

- The Linux `.tar.gz` package's `qxcb` platform plugin failed to load on a
  clean Fedora with "libxcb-icccm.so.4: cannot open shared object file"
  (and the same for `libxcb-image`, `libxcb-keysyms`, `libxcb-render-util`)
  -- reproduced by running the actual v2.6.1 release asset in a bare
  `fedora:44` container. `scripts/collect_linux_deps.sh`'s system-library
  regex treated every `libxcb-*` as part of the base X11/xcb stack the
  target machine is assumed to already have, when these four are actually
  the separate "xcb-util" convenience libraries Qt's own xcb plugin links
  against -- present on the Ubuntu build machine as a `qt6-base-dev`
  dependency, so the gap never showed up building or packaging there, but
  absent from a stock Fedora install. Narrowed the regex to the real X11/xcb
  protocol libraries so these four fall through and get bundled like any
  other Qt-side dependency, same as ICU/harfbuzz/etc. already are. Verified
  by rebuilding the package and running it in a clean `fedora:44` container
  with no Qt or `xcb-util-*` packages installed.

- The same package failed the same way on a clean Arch install, but with
  "libselinux.so.1: cannot open shared object file" instead -- Arch has no
  SELinux support and no `libselinux` package at all (nothing to tell an
  Arch user to install), while the Ubuntu build machine's `libmount`/`libgio`/
  etc. happen to be linked against it, so `collect_linux_deps.sh` had
  `selinux` lumped in with the actual glibc family (`libc`/`libm`/`libdl`/...)
  as always-present. Dropped it from that group so it gets bundled too.
  Verified the same way, in a clean `archlinux/base` container.

## [2.6.1] - 2026-09-11

### Fixed

- The Linux `.tar.gz` package's CI build never installed `qt6-wayland`, so the
  build machine had no Wayland QPA plugin for `collect_linux_deps.sh` to
  bundle -- every 2.6.0 Linux package shipped with `xcb` only, failing to
  start under a native Wayland session (e.g. Fedora/GNOME) with "Could not
  find the Qt platform plugin wayland".

## [2.6.0] - 2026-09-11

### Added

- The Linux `.tar.gz` package now bundles Qt itself, instead of assuming the
  target machine already has a matching system Qt 6 install. It ships next
  to a `lib/` and `plugins/` directory containing everything the app's Qt
  modules pull in (found the same way `windeployqt` does for the Windows
  installer -- by walking the actual shared-library dependency graph, not a
  fixed list), so it now runs on a bare Linux machine the same way the
  Windows installer already ran on a machine without Qt or MinGW installed.
  Still assumes glibc and the X11/Wayland/GL stack a Linux desktop already
  has, the same way the Windows build assumes `user32.dll` and friends.

### Fixed

- The Windows installer's `ldd` safety-net sweep (the one that catches a Qt
  module's own third-party DLL windeployqt doesn't know about -- see the
  2.5.1 entry below) silently did nothing whenever CPack was packaged from
  outside a Git Bash terminal, including `release.yml`'s own Windows runner,
  which defaults to PowerShell. A bare `bash.exe` subprocess never sources
  the profile that puts Git's own `usr/bin` -- where `ldd.exe` lives -- on
  `PATH`, so every release built so far had quietly skipped that check.

## [2.5.4] - 2026-09-11

### Fixed

- Several widgets (the serial terminal's frame among them) could look
  different depending on which Qt build compiled the app,
  because this app draws its whole theme on top of whatever native OS
  style is active (see `theme/stylesheet.cpp`), and any widget property
  that stylesheet doesn't cover fell back to that native style's own
  default -- which isn't guaranteed to render the same across Qt
  distributions (the official Qt installer kit most contributors build
  with locally vs. MSYS2's Qt6 packages, used by `release.yml`). `main.cpp`
  now forces the built-in, OS-independent **Fusion** style at startup, so
  every such gap renders identically everywhere instead of silently
  drifting with whichever Qt build produced the binary.

- On Windows, clicking "Update Now" launched the installer and quit
  TraceView, but nothing ever brought it back -- the installer's own
  Finish page was never configured to relaunch anything, so an update
  just... closed the app. `UpdateInstaller::install()` now writes a small
  PowerShell script that waits for this process to exit, runs the NSIS
  installer fully silently (`/S`, no wizard pages at all), and relaunches
  TraceView from the same path it was already running from. One prompt is
  still unavoidable: Windows' own UAC consent dialog, since the installer
  requires admin rights to write to Program Files -- `/S` only removes the
  installer's *own* wizard, not that OS-level gate.

## [2.5.3] - 2026-09-11

### Fixed

- The self-updater reported "TraceView-*-windows-x64.exe is not listed in
  SHA256SUMS.txt" for every release, because `release.yml`'s Windows
  checksum step wrote its line with `-NoNewline`. With no newline to
  separate it, the `publish` job's `cat sha256-windows.txt sha256-linux.txt
  > SHA256SUMS.txt` glued the Windows line directly onto the start of the
  Linux one -- `UpdateDownloader`'s parser (correctly) only matches a
  filename that is the *last* token on its own line, so the Windows asset's
  line was never found once the two were merged. Removed `-NoNewline`.

## [2.5.2] - 2026-09-11

### Fixed

- The serial monitor's terminal widget could show a visible frame/border
  around it or not, depending entirely on which Qt build compiled the app --
  this app's global stylesheet has no rule for `QPlainTextEdit` at all (see
  `lib/diagram/diagramblockconfigdialog.cpp`'s own long-standing note on the
  same gap), so it fell back to whatever the active native `QStyle` draws by
  default, and that can differ between Qt distributions (e.g. the official
  Qt installer kit most contributors build with locally vs. MSYS2's Qt6
  packages, used by `.github/workflows/release.yml`). `SerialTerminalWidget`
  now forces `QFrame::NoFrame` explicitly, so it looks the same everywhere.

## [2.5.1] - 2026-09-11

### Fixed

- The Windows installer published by `.github/workflows/release.yml` failed
  to start (`libbrotlidec.dll não foi encontrado`) because that build uses
  MSYS2's Qt, whose `Qt6Network.dll` links against a separate Brotli DLL
  that `windeployqt --compiler-runtime` doesn't know to bundle (the official
  Qt installer's kit most contributors build with locally doesn't hit this
  at all). A new `scripts/collect_windows_deps.sh`, run right after
  `windeployqt` during packaging, walks `ldd` over every deployed
  `.exe`/`.dll` and copies in whatever else it resolves outside Windows'
  own system directories -- catching this and any similar gap generically
  instead of hardcoding one more DLL name.

## [2.5.0] - 2026-09-11

### Added

- **Self-update.** TraceView checks GitHub Releases for a newer version on
  startup (at most once a day) and from the new **Updates** category in
  Settings, which also has a "Check now" button and an on/off toggle for the
  automatic check. Finding one only shows a confirm/skip prompt with the
  release notes -- nothing downloads or installs without clicking
  "Update Now". Windows downloads and runs the NSIS installer; Linux extracts
  the `.tar.gz` and swaps it in over the current install directory once
  TraceView quits (falls back to pointing at the release page if that
  directory isn't writable by the current user). Every downloaded package is
  checked against a `SHA256SUMS.txt` published alongside it before anything
  runs. `.github/workflows/release.yml` now builds and publishes both
  packages (as a GitHub Release) whenever a `vX.Y.Z` tag is pushed -- see
  CONTRIBUTING.md's release flow.

## [2.4.0] - 2026-09-02

### Added

- **Settings center** — a Settings tab opened from **File ▸ Settings…**
  (`Ctrl+,`), the same open-on-demand closable tab as the OTA and BTP Traffic
  monitors. It groups application preferences into General, Appearance,
  Dashboard, Terminal, Connections and Diagnostics, each row in the navigation
  list carrying its own glyph. Rendering has Low (15 FPS), Medium (30 FPS),
  High (60 FPS) and Custom profiles; terminal scrollback/wrapping/follow-output/
  cursor, recent project retention, startup auto-connect and reconnect cadence
  are all configurable. Theme and font apply immediately. Language and
  diagnostic history bounds clearly offer an in-app restart because their
  changes are applied when a new application session starts.

### Added

- The serial terminal now renders TinyShell's live command-token colours:
  modules use the theme warning/dark-yellow pen, functions use the accent/blue
  pen, and arguments return to the normal foreground. ANSI 30 and 34 join the
  existing supported SGR subset, including theme-switch retinting.

- Added the **Text Board** dashboard widget (`text_board`) for low-rate,
  formatted UTF-8 telemetry. Each sample replaces the complete board instead
  of appending, fixed-width spacing is preserved, and the font automatically
  shrinks or grows to keep the whole report inside the resized cell. Its
  properties bind a device/source/topic and default to a 3000 ms request
  period (approximately 0.33 Hz). `TelemetryFieldRouter`/`Backend` now expose
  validated whole-topic `UTF8` samples alongside numeric `PACKED_LE` fields.

- **Hub children recover on their own.** A device behind a hub never
  handshakes, so a robot rebooting used to leave its card reading
  "connected" while its charts silently went dead until the operator
  reconnected it by hand. Now, while at least one hub child is connected,
  TraceView subscribes to that hub's `hub.peers` topic and reconciles it
  against every child once a second:
  - a robot that stays silent for ~8 s (its `hub.peers` `online` flag off,
    debounced so a busy control loop or one missed `STATUS` doesn't flap
    the card) paints the card amber — "robot not responding" — without
    touching the link to the hub itself;
  - a **boot_id change** (the robot power-cycled, so its per-boot
    subscription state is gone) re-requests that robot's catalog, and once
    the fresh `MANIFEST_DATA` lands, every subscription for it is re-sent
    against the new boot. A robot that merely dropped out of range and came
    back on the *same* boot needs nothing — its catalog is still valid and
    its subscriptions self-heal on the next lease renewal, so this
    deliberately does **not** re-request on every online blip (doing so
    turned a flaky link into a `MANIFEST_REQUEST` storm that could stall
    the hub's serial link).

  `BtpBackend::onPeerPresence()` is the new hook MainWindow feeds;
  `SubscriptionManager::onPeerRebooted()` is the per-source re-subscribe.
  A `Device` grew live-mirrored `peerOnline`/`peerBootId` fields (not
  persisted, same as `connected`), and `DeviceLinkState` a `PeerStale`
  state. The child's catalog retry timer no longer stops once the catalog
  arrives — it slows to a 20 s backstop. See the new "Talking to TraceView"
  section in the README for the device-side contract this assumes.

- **A hub child gets its catalog without a robot reset.** Two gaps closed
  after bench testing: `onPeerPresence()` now also re-arms the fast catalog
  retry when the robot is reported online but *no* catalog has ever
  arrived (not only on a boot_id change — which can't be detected until a
  first catalog sets the baseline), and while no catalog has arrived the
  retry backs off to 8 s rather than the 20 s reboot-backstop. Separately,
  the console/hub backend re-runs the dongle's full enumeration on its
  keepalive tick while its own catalog is still empty — the single
  enumeration on session-established can be lost, and without the dongle's
  `hub.peers` schema a child's presence and "Source ID" list never resolve.

### Internal

- `test_manifestclient` covers the last piece of pure protocol logic that
  had none: when a MANIFEST_REQUEST is worth sending (the config-revision
  gate that makes a reconnect cheap, the wildcard guard that keeps "ask
  this robot" from becoming "enumerate everything", the per-source
  cooldown that stops an unknown-schema sample stream flooding the link),
  and a bounds-checked walk over the response — every truncation point,
  an inconsistent `record_size`, an unsupported `manifest_format_version`,
  and NOT_MODIFIED carrying topic records that must not be applied.

## [2.3.0] - 2026-08-25

### Added

- **Hub channels** — a third `TransportType` (`HubChannel`) for a device
  that has no wire of its own and instead multiplexes over *another*
  device's connection. This is what turns the dongle from a cable into a
  hub: the desktop opens one connection to it and talks to it as an
  ordinary BTP device, and every robot behind its radio becomes its own
  `Device`, with its own manifest, charts and terminal, riding that same
  single cable.

  `HubTransport` (`lib/core/hubtransport.h`) is a third `Transport`
  implementation, so nothing above it had to learn a new shape. Inbound,
  the parent's `BtpSession` offers every decoded frame's raw octets tagged
  with its header's `source_id` and each child claims the ones matching its
  own robot's — that single comparison is the whole demux, with no routing
  table and no per-message-type case. Outbound, the child encodes under the
  ESP-NOW profile and the parent adds only the cable's framing. Nothing in
  either direction re-encodes, re-fragments or recomputes a CRC, which is
  what lets an end-to-end seal verify at the far end: the parent holds no
  key for the traffic it carries. Configured by `parentDeviceId` plus
  `peerSourceId` — the robot's permanent BTP address, deliberately *not*
  the dongle's `hub.peers` channel index, which is assigned in the order
  peers were first heard and would silently re-point a saved project at a
  different robot after a dongle reboot. See `docs/DEVICES.md`.
- **Live robot picker** — the "Robot source_id" field in Device Settings
  lists the peers the hub has actually heard (channel, address,
  online/offline with an age, MAC in the item's tooltip), decoded from the
  dongle's own `hub.peers` telemetry topic and re-polled at 1 Hz for as
  long as the dialog stays open. The topic and its six fields are resolved
  out of the hub's catalog **by name**, never by a hardcoded id:
  telemetry.md section 1 makes both local to a source's namespace, so they
  are the dongle's to renumber and only the names are a contract between
  the repositories. Reassembly lives in `HubPeerAccumulator`
  (`lib/devices/hubpeeraccumulator.h`), below the UI layer and tested
  without a QWidget. The combo stays editable, so a robot the hub hasn't
  heard yet can still be addressed by hand.
- **OTA Update tab** — push a firmware `.bin` to a robot over Wi-Fi
  (File → Upload Firmware (OTA)…), talking to bally_OS's `lib/OTAUpdater`
  HTTP side channel: `GET /status` for live reachability and the version
  each robot reports it is running, `POST /update` with the raw body for
  the upload, with a progress bar per row. Passwords are typed per device
  and only persisted into `.tvproj` if "Remember" is ticked. `*.local`
  addresses are resolved by our own multicast query (`MdnsResolver`)
  before Qt would hand them to the OS resolver — the path that simply
  fails on Windows without Bonjour installed — falling back to the OS
  resolver if that gets no answer. Polls only while the tab is visible.
  See `docs/OTA.md`.
- **Sealed channels** — `include/bally_channels.h`, the table answering
  "whose message is this, and which key opens it", now exists here as the
  third of three byte-identical copies (bally_OS, bally_dongle,
  TraceView), each guarded by a SHA-256 committed beside it. BTP has no
  key-id field on the wire, so that agreement is product convention rather
  than protocol — and three unenforced copies would drift silently, the
  first device added after a divergence simply not working.
- Per-widget device pickers in the chart/gauge config editors now resolve
  `sourceId`/`topicId` against each device's announced catalog, showing
  readable topic and field names instead of bare hex.

### Changed

- **Device Settings** — Name/Description moved into a "General" group, so
  they are no longer the only fields in the dialog without one; both gained
  tooltips. The reported-catalog block now prints each field's numeric id
  alongside its name: the manifest's human-readable name is a convenience
  TELEMETRY.md asks for, not a guarantee, so the id a field is actually
  addressed by on the wire stays visible for cross-checking. The catalog
  also refreshes when `MANIFEST_DATA` actually arrives rather than only on
  next open — it lands after the handshake, so an open dialog used to show
  an empty list.
- `DeviceCard` dropped its comm-type label line. With only `CommType::Btp`
  existing, it and the reported line below it both printed the bare word
  "BTP"; the reported line now leads with "v"/"ID" instead of repeating it.
- The whole repository is now `clang-format` clean, in one mechanical
  commit listed in `.git-blame-ignore-revs`. `CONTRIBUTING.md` had asked
  for this since it was written, but nothing enforced it and two
  conventions had grown side by side. `scripts/check_style.py` also covers
  `tests/` and `tools/` now, and excludes `lib/vendor` and
  `include/bally_channels.h` — code whose bytes belong to someone else.

### Fixed

- **OTA status polling cancelled itself.** A repeat `checkStatus()` aborted
  the request already running, and the tab polls every second while a
  request is allowed four — so any device answering slower than the poll
  interval had every attempt cancelled by the next tick and never resolved
  once, leaving its row on "Checking…" indefinitely with no error tooltip
  to explain it. Repeat polls now coalesce into the request in flight. That
  failure hit hardest exactly where it mattered most: a host that is up but
  slow to answer.
- **The robot's reported firmware version was parsed and thrown away.** It
  now has its own column, cleared when the device is unreachable.
- **mDNS A-records were parsed through signed overflow.** The first octet
  was shifted left by 24 as an `int`, which is undefined for any value
  ≥ 128 — that is every address in 128.0.0.0/1, including the 192.168.x.x
  range a robot on a home network actually gets. Widened to `quint32`
  first, matching the idiom used everywhere else in this codebase.
- `checkStatus()` with an empty address reported unreachable with an empty
  tooltip, making an unconfigured device indistinguishable from an
  unreachable one — the exact thing that tooltip exists to prevent.

### Performance

- `TelemetrySeriesBuffer::values()` is cached instead of rebuilt. A chart
  calls it once per series on every paint frame, and it was allocating and
  copying the whole series each time: 2000 reads of a 5000-sample buffer
  measured 199ms, against 13ms for the 400k appends that filled it — the
  read path costing an order of magnitude more than the write path it
  exists to serve. Cached, the same 2000 reads are unmeasurable.
- Opening a `.blog` no longer relayouts per cell or measures the whole file
  to size its columns. A robot's SD-card log runs to tens of thousands of
  entries, and both costs scaled with it.

### Removed

- The **synthetic device** tool (`tools/synthetic_device`) and its
  `docs/SYNTHETIC_DEVICE.md`. Real hardware and the hub made it redundant.
- `commTypeLabel()`, `DeviceConnection::hubTransport()` and
  `DashboardCell::isResizable()` — no callers. The first also left a stale
  comment describing `backend()` as HubChannel-only, which it is not.

### Internal

- `MainWindow` had declared `hubPeersFor()`, `onHubPeerFieldSample()` and
  `deviceSelfSourceId()` in its header, with doc comments describing all
  three, and defined none of them — it compiled because they are private
  members nobody called, so moc never referenced them. All three now exist,
  and `refreshPropertiesPanelDevices()` calls `deviceSelfSourceId()`
  instead of repeating its branch inline, as its comment already claimed.
- New test suites: `test_hubpeeraccumulator`, `test_otaclient`,
  `test_clocksync`. `ClockSync` was one of two protocol modules with no
  coverage at all despite being pure logic; its reply correlation and its
  drift decision (in both directions) are now pinned. 32 suites total.

## [2.2.0] - 2026-08-21

### Added

- **Logs tab** — opens a bally_OS `.blog` file (the robot's SD-card event
  log: a headerless, back-to-back sequence of BTP v1 `Log` frames) and
  lists every decoded entry in a table, one row per message, showing its
  raw `timestamp_us`, severity, source/boot id, sequence and text.
  `LogFileReader` (`lib/protocol/logfilereader.h`) decodes each frame
  against the EspNow transport profile and reassembles multi-fragment
  messages the same way the firmware wrote them (sequential, in order); a
  corrupted or truncated frame is skipped rather than failing the whole
  file. `LogViewer` (`lib/logs/logviewer.h`) is the read-only table itself,
  wired into a new Ribbon tab alongside Run/Layout/Devices — no undo stack,
  nothing persisted into `.tvproj`, since opening a file is the only state.
- **USB HID transport** — a device can now connect over USB HID instead of
  a serial port: a new "Transport" combo in Add/Edit Device (`Device
  Config Dialog`) toggles between the port/baud/line-terminator fields
  (Serial) and a USB device picker (UsbHid), speaking BTP v1.1.0's
  `usb_hid` profile (BTP ADR 0011) to a dongle that exposes a composite
  CDC+HID USB device. `UsbHidManager` (`lib/core/usbhidmanager.h`) is the
  `hidapi`-backed transport — reports are `[report_id][valid_length]
  [payload...padding]`, since a fixed-size HID report always sends its
  full byte count zero-padded, so the explicit length prefix is what lets
  the receiver tell real data from padding; reading runs on its own
  polling thread, `hidapi` having no `readyRead` equivalent. `BtpSession`
  now takes a `btp::TransportProfile` and branches its decode path on it —
  Serial mode keeps incremental COBS decoding, UsbHid mode decodes each
  already-bounded HID report directly, no COBS — both still share the same
  fragment reassembler. USB HID devices have no console/raw-byte channel
  at all, so raw-text control-widget commands go nowhere for them, same
  "went nowhere" contract a closed serial port already had; the serial
  monitor widget is unaffected since its inbound/outbound path already
  runs over a real BTP `TERMINAL` frame under both transports. See
  `docs/DEVICES.md` and `docs/PROTOCOL.md`.

### Changed

- Devices tab: `DeviceConfigDialog`'s "Reported by device" fields
  (`btpVersion`/`btpId`) are now read-only, populated from the actual BTP
  handshake (`HELLO_RESULT`'s `selected_version`/`source_id`,
  `BtpBackend`/`Backend::deviceIdentified`) instead of being freely-typed
  text — and, like `connected`, no longer persisted into `.tvproj` since
  they're live session state, not configuration. Dropped the `chipType`
  field: nothing in the BTP protocol as implemented reports a chip/model,
  so there was no real data to back it. See `docs/DEVICES.md`.

## [2.1.1] - 2026-08-18

### Changed

- `DashboardCell`'s idle `palette.border` outline is now skipped for
  headerless controls (push button/toggle switch/slider,
  `widgets/controlwidgets.cpp`) — they already read as bare controls rather
  than cards, and the outline fought that. Headered kinds (chart, gauge,
  serial monitor) keep the outline; both still pick up the accent selection
  outline. See `docs/VISUAL_IDENTITY.md`.

### Removed

- Hid the **Debug** menu (chart-performance debug window) from the menu
  bar — not meant for end users. The window and its code are untouched
  (`DebugChartsWindow`, `onDebug()`), just not reachable from the UI for now.

## [2.1.0] - 2026-08-18

### Added

- **Devices tab** (`DevicesGrid`, alongside **Run** and **Layout**): devices
  are now managed as their own first-class list instead of a single
  port/baud pair on the Run tab. Each `DeviceCard` shows a name, live
  connection dot, and a gear button opening `DeviceConfigDialog` to edit
  its connection (port + refresh, baud, line terminator), description, and
  BTP manifest fields. **Add Device**/**Remove Device** mirror the Layout
  tab's own Add/Remove pair; devices persist into `.tvproj` under a new
  `devices` section (see `docs/DEVICES.md`).
- **Multiple simultaneous device connections**: each device now owns an
  independent `DeviceConnection` (its own `SerialManager` + `Backend`), so
  several BTP sessions can run side by side instead of one shared
  connection for the whole project. Connecting is ambient — a configured
  device retries its port every few seconds in the background until it
  comes online, and silently recovers from an unplug/replug with no user
  action needed.
- **Per-widget device targeting**: every dashboard widget that talks to a
  device (chart, gauge, push button/toggle/slider, serial monitor) now has
  its own "Device" picker in its config editor — there's no single active
  device for the whole project anymore, and each cell's header status dot
  reflects its own device's connection state.
- Undo/redo now tracks the Devices tab too: adding, removing, and editing
  a device is its own undoable step, on a separate stack from the
  dashboard's so Ctrl+Z/Ctrl+Y always act on whichever tab is visible
  (`QUndoGroup`).
- **Ctrl+Tab** / **Ctrl+Shift+Tab** cycles forward/backward through a
  project's workspaces from anywhere in the window, no need to open the
  workspace switcher first.

### Changed

- The Run tab no longer hosts a port/baud/connect bar — that configuration
  moved to the Devices tab. Run now shows a read-only strip of every
  configured device's name and connection dot instead.
- Line chart rendering switched from `QPainterPath` to a plain
  `QPolygonF`/`drawPolyline()`, plus removed a few redundant per-frame
  recomputations — noticeably cheaper to repaint for series with 100+
  points (see `tools/chart_benchmark`).

## [2.0.0] - 2026-08-17

### Added

- Multiple workspaces per project (`WorkspaceManager`, `WorkspaceSwitcher`):
  a project now holds N independently named dashboard layouts, switchable
  from a button in the status bar. Each workspace wraps its own
  `DashboardGrid` JSON payload under the new `workspaces` section of the
  `.tvproj` format; opening a project saved before workspaces existed
  migrates its single layout into one `"Default"` workspace.
- Multi-select and grouping on the dashboard grid: Ctrl-click or a
  rubber-band drag over empty space selects several widgets at once, and
  **Group**/**Ungroup** (`DashboardGrid::groupSelected`/`ungroupSelected`)
  locks a selection's positions together so grouped widgets always select,
  move, and resize as one rigid unit — undoable like any other grid edit.
  The **Layers** panel reflects multi-selection and group membership.
- Dockable **Layers**/**Properties** panels (`PanelDockController`,
  `DockablePanel`, `DockDropIndicator`, `DockResizeGrip`): both panels can
  now be dragged to any edge of the canvas or pulled off into a floating
  window, and resized once there. Each panel's position/size persists via
  `QSettings` across restarts. This intentionally avoids
  `QMainWindow`/`QDockWidget` so the canvas never resizes to make room for a
  docked panel.
- 7 new color themes alongside Dark/Light: **Wood**, **Black**, **Matrix**,
  **Synthwave**, **Amber**, **Arctic**, **Sakura** (see
  `docs/THEMING.md`).
- Font selection (**View → Font**), independent of the color theme
  (`FontManager`): System Default, Consolas, Georgia, Verdana — applied
  directly to `QApplication` so any font pairs with any theme.
- Redesigned **Toggle Switch** control widget: an animated,
  iOS/Android-style slide switch (`ToggleSwitch`) replacing the previous
  plain push-button look.
- **Donate** dialog (menu bar): a Pix QR code (bundled `qrcodegen` vendor
  library) plus an international donation note.

### Changed

- Ribbon icons reworked for visual consistency across the new themes.
- Push Button, Toggle Switch, and Slider control widgets now dim/adjust
  their appearance in dashboard edit mode (`setEditModeHint`).

## [1.0.3] - 2026-08-17

### Added

- Language switching (**View → Language**): a `LanguageManager` registers
  selectable UI languages, persists the choice via `QSettings`, and installs
  the matching translator (plus Qt's own base translation, so native dialog
  chrome follows along) on restart.
- Translations covering the UI/dashboard/protocol layers for Portuguese
  (Brazil), Spanish, French, German, Italian, Russian, Chinese (Simplified),
  and Japanese (`translations/traceview_*.ts`).

## [1.0.2] - 2026-08-16

### Added

- Theme system (`ThemePalette`, `ThemeManager`) with Dark/Light templates,
  selectable from **View → Theme**, persisted via `QSettings`.
- Configurable dashboard grid (`DashboardGrid`): add/remove widgets,
  drag/resize them into a grid, lock the layout, all gated behind a
  "Configure Layout" edit-mode toggle.
- Dashboard layering: widgets may now overlap (only out-of-bounds placement
  is rejected), stacking order is the item's position in the project's item
  list, and four new ribbon actions (**To Front** / **Forward** /
  **Backward** / **To Back**) reorder it, undoable like any other grid edit.
  A **Layers** panel (`LayersPanel`) lists every item on the grid, front-most
  first, and selecting a row selects/raises that item on the canvas.
- Pinnable **Properties** and **Layers** side panels: pinning a panel keeps
  it visible on the Layout tab even with nothing selected; unpinned, it only
  shows while something is selected.
- Project save/load (`ProjectStore`) to `.tvproj` JSON files, structured
  as independent extensible sections (only `dashboard` exists so far).
- Ribbon-style **Configure Project** tab (icon buttons for edit-mode
  toggle and adding widgets) and a disabled **Run** tab placeholder for
  future serial-port configuration.
- **File**, **View**, and **About** menus; the About dialog shows the app
  version and the Qt version used to build/run it.
- 3 chart widgets (Line, Bar, Gauge) used to exercise the grid before real
  telemetry visualizations exist; line chart markers and legend fixes.
- Event/command settings for the control widgets (Push Button: on
  press/release commands, momentary vs. pulse mode, repeat-while-held,
  long-press action, debounce, confirm-before-sending; Toggle Switch:
  on/off commands, confirm-before-toggling; Slider: command template,
  continuous-vs-on-release send mode with throttle) and a config editor
  for the Gauge widget (value source, fixed min/max, unit, decimals).
- Debug menu (**Show synthetic data**, **Show statistics**) and a debug
  charts window for exercising chart layouts without live telemetry.

### Changed

- Telemetry access now goes through an abstract `Backend` interface
  (`lib/backend/backend.h`) instead of BTP-specific classes directly —
  `MainWindow` only knows `Backend`, with `BtpBackend` as the sole
  implementation today. See the README's "Architecture" section.
