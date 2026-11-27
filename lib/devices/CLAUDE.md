# lib/devices — devices model and UI (traceview_devices)

The Device model and the Devices tab. No protocol, QSerialPort, hidapi or
Bluetooth here: MainWindow injects port lists, catalogs, hub peers and BLE
scans as providers. Manual: `docs/DEVICES.md`.

| File | What |
|---|---|
| `device.h` | `Device` (config + live fields), `DeviceLink` (several links per device), link resolution by robot name, `DeviceLinkCycler`, hub child presence, `HubBindingTable`, `hubChannelSourceId()`, JSON |
| `devicesgrid.h` | The Devices tab grid; opens the config dialog; live-state mirrors (not undoable) |
| `devicecard.h` | One device's card |
| `devicecommands.h` | QUndoCommands for add/remove/update |
| `deviceconfigdialog.h` | Device settings dialog |
| `robotlinkspanel.h`, `devicelinkstable.h` | Simple and advanced views of the device's links |
| `hubpeeraccumulator.h` | Rebuilds the dongle's `hub.peers` topic into rows |
| `tracekitdialog.h` | TraceKit firmware panel (settings, Wi-Fi, actions) |

Rules: a hub child stores the robot's `peerSourceId`, never the hub.peers
channel index; live fields (`connected`, `btpVersion`, `peer*`,
`activeLink`) are never persisted; edits go through `devicecommands.h`.
