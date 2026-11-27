# lib/core — the app shell (traceview_ui)

MainWindow and everything around it: transports, the per-device connection,
panels, chrome, Home, settings and the MCP app tools. Depends on every other
library; nothing depends on it.

## MainWindow (`mainwindow.h/.cpp`, ~7k lines: grep, don't read)
Owns the project, the DevicesGrid, the DashboardGrid, one DeviceConnection
and one DiagramScriptRuntime per device, the subscriptions of every widget
and the hub-child presence watch. Useful entry points to grep:
`applyDeviceTarget`, `applyDeviceChange`, `onDeviceAdded/Removed`,
`reattachHubChildren`, `refreshWidgetSubscriptions`, `loadDashboardJson`,
`applyBreakpointViewport`, `compactChromeActive`, `postStatus`,
`applyUserMode`, `buildRibbon`, `buildMenus`.

## Connections
| File | What |
|---|---|
| `transport.h` | Base of every transport: bytes in/out, state and error signals |
| `deviceconnection.h` | One device's Transport + Backend, reconnect with backoff, connection phase |
| `serialtransport.h`, `serialmanager.h` | Serial base (line terminator, port names) and the QSerialPort one |
| `androidusbserialtransport.h` | Serial on Android through the USB Host API |
| `usbhidmanager.h` | USB HID to the dongle (hidapi, reader thread) |
| `tcptransport.h` | TCP, with mDNS and a numeric fallback host |
| `bletransport.h`, `blediscoveryservice.h`, `blepermission.h` | BLE GATT transport, scan, OS permission |
| `hubtransport.h` | A child device multiplexed over a parent dongle's connection |
| `nearbyrobots.h` | Robots seen on any link, merged by name (Home page) |
| `serialwidgetbridge.h` | Wires control, serial monitor and robot log widgets to their device |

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
`agentapptools.cpp` (dashboard, project, appearance), `agentdevicetools.cpp`,
`agentpreferencetools.cpp`. A new user-facing action gets a tool here and an
entry in `docs/MCP.md`.
