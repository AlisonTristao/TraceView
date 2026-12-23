# lib/core — the app shell (traceview_ui)

MainWindow and everything around it: transports, the per-device connection,
panels, chrome, Home, settings and the MCP app tools. Depends on every other
library; nothing depends on it.

## MainWindow
One class (`mainwindow.h`, ~1k lines: read the part you need) owning the
project, DevicesGrid, DashboardGrid, one DeviceConnection and one
DiagramScriptRuntime per device, widget subscriptions and the hub-child
presence watch. Its methods are split by area; each file opens with a line
saying what it holds:

| File | Area |
|---|---|
| `mainwindow.cpp` | constructor, startup, status and notifications, window events |
| `mainwindow_devices.cpp` | device add/remove/update, `createDeviceConnection` |
| `mainwindow_links.cpp` | `applyDeviceTarget`, hub binding, auto targets, link cycling |
| `mainwindow_hub.cpp` | hub.peers watches, `reconcileHubChildPresence` |
| `mainwindow_telemetry.cpp` | `refreshWidgetSubscriptions`, background telemetry, binding resolution |
| `mainwindow_ribbon.cpp` | `buildRibbon`, ribbon icons, `onRibbonTabChanged`, edit mode |
| `mainwindow_menus.cpp` | `buildMenus`, `applyUserMode`, appearance and recent-files menus |
| `mainwindow_layout.cpp` | breakpoints, `applyBreakpointViewport`, `compactChromeActive` |
| `mainwindow_panels.cpp` | layers and properties panels, selection, add widget |
| `mainwindow_workspaces.cpp` | workspace strip, workspace CRUD, `loadDashboardJson` |
| `mainwindow_project.cpp` | new/open/save, unsaved changes, gallery, recent files |
| `mainwindow_home.cpp` | Home tab |
| `mainwindow_tabs.cpp` | closable tabs: logs, OTA, BTP monitor, settings, device tools |
| `mainwindow_updates.cpp` | update check, download, install |
| `mainwindow_p.h` | constants and helpers shared by these files only |

A new MainWindow method goes in the file of its area; declare it in
`mainwindow.h` next to its neighbours.

## Connections
| File | What |
|---|---|
| `transport.h` | Base of every transport: bytes in/out, state and error signals |
| `deviceconnection.h` | One device's Transport + Backend, reconnect with backoff, connection phase |
| `serialtransport.h`, `serialmanager.h` | Serial base (line terminator, port names) and the QSerialPort one |
| `serialportlist.h` | The OS's serial ports, fresh or through the app's shared cache |
| `androidusbserialtransport.h` | Serial on Android through the USB Host API |
| `usbhidmanager.h` | USB HID to the dongle (hidapi, reader thread) |
| `tcptransport.h` | TCP, with mDNS and a numeric fallback host |
| `bletransport.h`, `blediscoveryservice.h`, `blepermission.h` | BLE GATT transport, scan, OS permission |
| `hubtransport.h` | A child device multiplexed over a parent dongle's connection |
| `nearbyrobots.h` | Robots seen on any link, merged by name (Home page) |
| `serialwidgetbridge.h` | Wires control, serial monitor and robot log widgets to their device |
| `scriptbridgehost.h` | Script bridge's app side: device/topic names, subscriptions, commands (docs/SCRIPT_BRIDGE.md) |

## Windows, panels, chrome
| File | What |
|---|---|
| `ribbon.h`, `ribbontabbar.h`, `ribbonicons.h` | Ribbon tabs/pages and their icons |
| `propertiespanel.h`, `layerspanel.h`, `dockablepanel*.h`, `paneldockcontroller.h`, `dockresizegrip.h`, `dockdropindicator.h` | Dockable/floating side panels |
| `workspacestrip.h`, `appnavbar.h`, `devicepreviewframe.h` | Workspace chips, compact bottom bar, Small/Medium preview frame |
| `homepage.h` | Home tab: continue, projects, gallery, nearby robots |
| `settingspage.h`, `appearancecatalog.h`, `paletteeditordialog.h` | Settings, every appearance option, palette editor |
| `notificationbell.h`, `notificationpanel.h`, `notificationlistview.h`, `notificationtoasts.h` | Notification bell, panel and pop-up cards |
| `usermodemanager.h`, `logindialog.h`, `manageusersdialog.h` | User vs Developer mode and accounts |
| `dashboardgallerydialog.h`, `iconpickerdialog.h`, `shortcutsdialog.h`, `aboutdialog.h`, `donatedialog.h`, `updateavailabledialog.h` | Dialogs |
| `debugchartswindow.h` | Developer-only chart stress window |
| `startuploadingoverlay.h`, `touchscroll.h`, `fontmenuaction.h`, `applog.h` | Startup cover, kinetic scroll, font menu, file logger |

## MCP tools
`agentapptools.cpp` (registration, app state, signals) and
`agentapptools_{workspaces,widgets,view,project}.cpp`, `agentdevicetools.cpp`,
`agentpreferencetools.cpp`. A new user-facing action gets a tool here and an
entry in `docs/MCP.md`.
