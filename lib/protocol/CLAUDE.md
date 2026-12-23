# lib/protocol — BTP client (traceview_protocol)

Turns transport bytes into telemetry and sends commands, on top of the BTP
library (`btp::`, sources under the build's `_deps/btp-src`). QtCore only, no
widgets. Manual: `docs/PROTOCOL.md`; the spec is in the BTP repo's `docs/`.

| File | What |
|---|---|
| `btpbackend.h` | The Backend for BTP: owns and wires everything below plus `btp::Node`; console, direct (TCP/BLE/robot serial) and hub-child roles |
| `btpsession.h` | Framing (COBS stream or pre-framed) and reassembly; raw frames for hub relay |
| `btpframe.h`, `telemetrysample.h`, `logentry.h`, `logseverity.h` | Value types |
| `monotonicclock.h` | The clock of every timeout and lease here; never the wall clock |
| `protocolrouter.h` | Dispatch by message type |
| `telemetrycatalog.h` | Source/topic/schema registry |
| `telemetryfieldrouter.h` | Decodes samples into per-field signals |
| `manifestclient.h`, `manifeststore.h` | MANIFEST_DATA -> catalog; on-disk manifest cache |
| `subscriptionmanager.h` | Folds widget interest into one SUBSCRIBE per topic; leases, STATUS |
| `commandclient.h` | Shell COMMAND_REQUEST/RESULT (control widgets, TraceKit queries); which control command waits, is skipped or refused |
| `btphandshake.h` | Watches for the dongle's "BTP/1 CONSOLE" line |
| `clocksync.h` | Corrects the dongle's clock |
| `hubbinder.h` | Tells the dongle which robot each hub child talks to |
| `channelseal.h`, `keyderivation.h` | AES-GCM channel B; password -> key (must match bally_OS) |
| `statusreport.h`, `logfilereader.h` | STATUS decode; `.blog` file reader |

Rules: every sealed message draws its sequence from the one shared endpoint
counter (AEAD nonce); relayed frames are never re-encoded; a field is bound
by (source, topic, field), never by position.
