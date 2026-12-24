# Qt Test suite (see TODO_ARQUITETURA.txt item 7 / CONTRIBUTING.md). Each
# test file is its own executable + CTest case, following the standard
# QTEST_MAIN one-binary-per-test-class pattern -- run all of them with
# `ctest` from the build directory, or a single one directly (e.g.
# `./tests/test_projectstore`).

find_package(Qt6 REQUIRED COMPONENTS Test Network)

function(add_traceview_test name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE Qt6::Test ${ARGN})
    add_test(NAME ${name} COMMAND ${name})
endfunction()

add_traceview_test(test_projectstore traceview_project)
add_traceview_test(test_workspacemanager traceview_project)
# The gallery card's icon, kept in the dashboard's own file (info()/setIcon()).
add_traceview_test(test_dashboardgallery_icon traceview_project)
add_traceview_test(test_dashboarditem traceview_dashboard)
add_traceview_test(test_widgetregistry traceview_dashboard)
add_traceview_test(test_dashboardgrid traceview_dashboard)
# Binding a widget by topic/field NAME (dashboard/bindingresolver.h): names
# re-pointing ids against another device's catalog, ids-only projects gaining
# names, unresolvable names falling back to ids, and the .tvproj round trip.
add_traceview_test(test_bindingresolver traceview_dashboard traceview_project)
# "Add all fields" in the chart editor (series by field name, automatic axes
# per unit, Y range from the declared ranges) and the unit/range a picked
# field prefills in the chart and gauge editors without clobbering the
# user's own values.
add_traceview_test(test_autochartconfig traceview_dashboard)
# The MCP server AI assistants drive TraceView through (lib/agent, see
# docs/MCP.md): argument validation, the JSON-RPC session, and the stdio relay
# talking to a real AgentBridgeServer over a uniquely named local socket.
add_traceview_test(test_agent traceview_agent)
# The script bridge's TCP server (lib/agent, see docs/SCRIPT_BRIDGE.md):
# hello, ping, list, subscribe/stream, commands with and without an id, and
# subscriptions released when a client goes.
add_traceview_test(test_scriptbridge traceview_agent)
# The scalar-sample dispatcher (one connection per Backend, a hash lookup per
# sample) and the shared repaint tick of the telemetry-fed widgets.
add_traceview_test(test_topicsampledispatcher traceview_dashboard)
# The Scene widget (dashboard/scenes): the scene registry, the line-follower
# scene's camera and drawing, the Furuta pendulum scene (inputs bound by name,
# angles and trail, the disturbance keys, a painted frame -- saved to
# $TRACELAB_FURUTA_SCENE_PNG when set) and the widget's config (editor and
# .tvproj round trip, bind by name, sample routing).
add_traceview_test(test_sceneregistry traceview_dashboard)
add_traceview_test(test_diffdrivescene traceview_dashboard)
add_traceview_test(test_furutascene traceview_dashboard)
add_traceview_test(test_scenewidget traceview_dashboard traceview_project)
# Devices panel data model/card/grid, plus its own JSON persistence (see
# lib/devices). Only traceview_devices; no dashboard/protocol dependency.
add_traceview_test(test_device traceview_devices)
add_traceview_test(test_deviceconfigdialog traceview_devices)
add_traceview_test(test_devicesgrid traceview_devices)
# The TraceKit panel against a fake device behind its Runner: applying settings,
# a reconnect in the middle of it, value texts, closing.
add_traceview_test(test_tracekitdialog traceview_devices)
# hub.peers reassembly -- six parallel variable-length arrays arriving one
# (field, element) at a time. Only traceview_devices: the accumulator lives
# below the protocol layer on purpose (see lib/devices/hubpeeraccumulator.h),
# so this exercises the decode with no BTP and no QWidget involved.
add_traceview_test(test_hubpeeraccumulator traceview_devices)
# The combine rule for a hub child's green/amber dot -- end-to-end robot frame
# vs the dongle's hub.peers fallback, the offline debounce, and the sticky
# "known" flag. Pure function (device.h), no MainWindow, no QWidget.
add_traceview_test(test_hubchildpresence traceview_devices)
add_traceview_test(test_chartdata traceview_dashboard)
# Round-number axis ticks and the chart style sheet (widgets/chartscale.h,
# widgets/chartstyle.h) -- pure functions, no painting.
add_traceview_test(test_chartscale traceview_dashboard)
add_traceview_test(test_chartstyle traceview_dashboard)
# Frame styles (card/control shapes, include/traceview/framestyle.h).
add_traceview_test(test_framestyle traceview_theme)
# Contrast and stylesheet checks of the design standard (skill ui-design).
add_traceview_test(test_uidesign traceview_theme)
# Decimal fields: both separators, adaptive arrows, commit on Enter/focus out
# (theme/doublespinbox.h).
add_traceview_test(test_doublespinbox traceview_theme)
# Appearance tokens and the appearance catalog/presets (core/appearancecatalog.h).
add_traceview_test(test_appearance traceview_ui)
add_traceview_test(test_controldata traceview_dashboard)
# The control style sheet, the LED widget and a paint smoke test of every
# control in every style (widgets/controlstyle.h, controlwidgets.h).
add_traceview_test(test_controlstyle traceview_dashboard)
# What the controls send and when: a held button always released, questions
# before sending, positions kept across workspaces, wheel and keyboard on a
# slider (dashboard/widgets/controlwidgets.h).
add_traceview_test(test_controlwidgets traceview_dashboard)
# A control bound to a device that refuses its command (core/serialwidgetbridge.h).
add_traceview_test(test_serialwidgetbridge traceview_ui)
# Layout hints and the layout review behind check_layout
# (dashboard/layoutadvisor.h).
add_traceview_test(test_layoutadvisor traceview_dashboard)
# topico 19: the dumb-terminal line model (\r/\b/\n handling) and keystroke
# forwarding are exercised directly with QTest -- CONTRIBUTING.md's "nothing
# UI-chrome-level" gap did not previously include any single-widget test,
# but the existing precedent (test_dashboardgrid uses QTest::mousePress on
# real QWidgets) already covers widget-level QTest usage in this repo.
add_traceview_test(test_serialterminalwidget traceview_dashboard)
# The multi-tab serial monitor: config migration (bare deviceId / {} -> one
# tab), the tab list, device-name labels, per-device inbound routing and the
# device-tagged outbound signal -- all widget-level, no transport.
add_traceview_test(test_serialmonitorwidget traceview_dashboard)
add_traceview_test(test_textboardwidget traceview_dashboard)
# The Audio Spectrum widget's signal side: FFT scaling, the jitter buffer's
# target/underrun/overflow rules and resampling (widgets/audiostream.h), and
# the widget decoding a stream topic -- with playback off, no sound card.
add_traceview_test(test_audiostream traceview_dashboard)
# The live robot-log table model: field mapping per column, severity
# foreground coloring, and the bounded ring (oldest dropped past kCapacity) --
# see lib/dashboard/widgets/robotlogmodel.h.
add_traceview_test(test_robotlogmodel traceview_dashboard)
# The multi-tab robot log widget: config migration (bare deviceId / {} -> one
# tab), the tab list, device-name labels, per-device inbound routing and
# per-tab Clear -- same coverage shape as test_serialmonitorwidget.
add_traceview_test(test_robotlogwidget traceview_dashboard)
# topico 26: a Device that connects THROUGH another Device. traceview_ui so
# it can build a real DeviceConnection/BtpBackend pair, which is what the
# multiplexing test drives -- no port and no hardware are involved.
add_traceview_test(test_hubtransport traceview_ui traceview_protocol btp::codec Qt6::Network)
# The three-implementations-one-contract check: this derives the same key
# octets as bally_OS's provisioner and the hub's console command, against a
# vector that provisioner actually produced.
add_traceview_test(test_keyderivation traceview_protocol)
# The dongle clock round trip: which COMMAND_RESULT counts as this client's
# reply, and when a drift is worth correcting. Real BtpSession/ProtocolRouter,
# no transport -- what the session would have written is decoded straight out
# of bytesToWrite(), the same way test_hubendpoint does it.
add_traceview_test(test_clocksync traceview_protocol btp::codec)
# The hub binding: what the desktop tells the dongle about which robot each
# child device speaks to. Same no-transport fixture as test_clocksync. Worth
# its own suite because every property here fails SILENTLY when it regresses
# -- an unbound child does not error, it gets its commands executed on the
# dongle instead of on its robot.
add_traceview_test(test_hubbinder traceview_protocol btp::codec)
# MANIFEST_REQUEST/MANIFEST_DATA: when a request is worth sending, and a
# bounds-checked walk over the response. Same no-transport fixture as
# test_clocksync -- requests are decoded out of bytesToWrite(), responses
# are fed in as hand-built payloads.
add_traceview_test(test_manifestclient traceview_protocol btp::codec)
# topico 28, desktop side: a child device as an ENDPOINT -- it originates its
# own traffic and every piece of it has to be addressed to its own robot.
add_traceview_test(test_hubendpoint traceview_ui traceview_protocol btp::codec)
# bally_channels.h is one of three byte-identical copies (see the test's own
# header comment). The absolute path is passed in rather than resolved at run
# time so the check cannot pass by silently finding nothing, and so it works
# from whatever directory ctest happens to run in.
add_traceview_test(test_ballychannels traceview_protocol btp::codec)
target_compile_definitions(test_ballychannels PRIVATE
    BALLY_CHANNELS_HEADER_PATH="${CMAKE_SOURCE_DIR}/include/bally_channels.h")
add_traceview_test(test_serialmanager traceview_ui)
# TCP transport -- an asynchronous local-server loopback covers connection,
# bidirectional bytes and clean close without requiring robot hardware.
add_traceview_test(test_tcptransport traceview_ui Qt6::Network)
# USB HID transport (BTP's "usb_hid" profile) -- mirrors
# test_serialmanager's shape/coverage (mostly the "can't reach real
# hardware in CI" paths: starts disconnected, closes/writes cleanly with
# nothing open, invalid target fails without crashing).
add_traceview_test(test_usbhidmanager traceview_ui)
# The same class over a fake hidapi defined by the test: what reaches the app
# when a device is closed, reopened or unplugged.
if(TRACEVIEW_ENABLE_USB_HID)
    add_traceview_test(test_usbhidsession traceview_ui hidapi::hidapi)
endif()
# One device's real connection (Transport + Backend pair, ambient reconnect
# intent) -- see lib/core/deviceconnection.h. traceview_ui so it can
# construct a BtpBackend the same way DeviceConnection itself does.
add_traceview_test(test_deviceconnection traceview_ui Qt6::Network btp::node btp::codec)
# MainWindow, DevicesGrid and DeviceConnection wired as in the app, against a
# robot on 127.0.0.1 (fakerobot.h, a real btp::Node behind a QTcpServer).
add_traceview_test(test_devicelifecycle traceview_ui Qt6::Network btp::node btp::codec)
target_sources(test_devicelifecycle PRIVATE ${CMAKE_SOURCE_DIR}/resources/projects/projects.qrc)
set_target_properties(test_devicelifecycle PROPERTIES AUTORCC ON)
# Developer/User access mode (lib/core/usermodemanager.h): default "admin"
# account seeding on first run, login/logout, and the account-management
# mutators' Developer-mode gating (refusing to touch accounts, or to drop
# the last remaining one, outside it). traceview_ui since UserModeManager
# lives under lib/core. Isolates every QSettings read/write to a throwaway
# directory (see the test's own initTestCase()) so it neither reads nor
# leaves behind the real TraceView account list.
add_traceview_test(test_usermodemanager traceview_ui)
# Accounts stored by earlier versions, and resuming the login on a new launch.
add_traceview_test(test_usermodelegacy traceview_ui)
add_traceview_test(test_mainwindowchrome traceview_ui)
# Closing the window, or a TraceKit panel in it, with an install running.
add_traceview_test(test_mainwindowclose traceview_ui traceview_ota)
# A device's script (lib/diagram): the engine itself, then the app keeping the
# running script in step with the project.
add_traceview_test(test_scriptruntime traceview_diagram Qt6::Qml)
add_traceview_test(test_devicescripts traceview_ui Qt6::Qml)
target_sources(test_devicescripts PRIVATE ${CMAKE_SOURCE_DIR}/resources/projects/projects.qrc)
set_target_properties(test_devicescripts PROPERTIES AUTORCC ON)
# What the MCP tools ask the user, and that access can be taken back.
add_traceview_test(test_agenttools traceview_ui Qt6::Qml)
target_sources(test_agenttools PRIVATE ${CMAKE_SOURCE_DIR}/resources/projects/projects.qrc)
set_target_properties(test_agenttools PROPERTIES AUTORCC ON)
# Live samples reach the charts of the open dashboard, for their topic only.
add_traceview_test(test_widgetsubscriptions traceview_ui)
# Disconnecting from the card or by the assistant tool, in the real window.
add_traceview_test(test_devicedisconnect traceview_ui Qt6::Network btp::node btp::codec)
# Opening on Home with the Dashboard hidden must not pick the phone layout.
add_traceview_test(test_startupbreakpoint traceview_ui)
# The built-in example is the startup dashboard that gets loaded behind Home.
target_sources(test_startupbreakpoint PRIVATE ${CMAKE_SOURCE_DIR}/resources/projects/projects.qrc)
set_target_properties(test_startupbreakpoint PROPERTIES AUTORCC ON)
# The app-wide look against the looks pinned to workspaces, and number fields
# of the Settings page that apply once typed.
add_traceview_test(test_workspaceappearance traceview_ui)
# Opening and saving a file of a newer TraceView through the MCP tools.
add_traceview_test(test_newerproject traceview_ui)
# Status messages as floating translucent cards over the dashboard.
add_traceview_test(test_notificationtoasts traceview_ui)

# Names and messages from a device or the network are never read as markup:
# labels, message dialogs and tooltips (theme/dialogchrome.h).
add_traceview_test(test_untrustedtext traceview_ui)

# Generic telemetry value types (lib/telemetry) -- no BTP dependency at all
# (traceview_telemetry links just Qt6::Core; see lib/CMakeLists.txt).
add_traceview_test(test_telemetryseriesbuffer traceview_telemetry)
add_traceview_test(test_telemetryhistory traceview_telemetry)

# BTP v1 client (topico 14) -- protocol/transport layer only, no QWidget
# dependency (traceview_protocol links just Qt6::Core and btp::codec; see
# lib/CMakeLists.txt). Satisfies topico 14's CRITERIO DE ACEITE "parser/
# protocolo possui testes sem QWidget".
add_traceview_test(test_telemetrycatalog traceview_protocol)
add_traceview_test(test_protocolrouter traceview_protocol)
add_traceview_test(test_btpsession traceview_protocol)
# topico 25: BtpSession's framing axis vs. its encode-profile axis, now that
# they are separate fields -- the EspNow-under-pre-framed combination, the
# never-re-encode contract of sendRawFrame(), and frameBytesReceived()'s
# per-fragment whole-frame octets. Kept in its own file so test_btpsession
# (the pre-existing behavior of the two real transports) stays untouched by
# that refactor.
add_traceview_test(test_btpsessionframing traceview_protocol)
add_traceview_test(test_btphandshake traceview_protocol)
# Graceful teardown of an established console session: exact
# CONTROL/SESSION_CLOSE wire payload, one-shot behavior, and producer
# sequence continuity with TERMINAL_IN.
add_traceview_test(test_sessionclose traceview_protocol btp::codec)
# Control commands to a robot on its own serial port: COMMAND_REQUEST out
# (a full 512-byte line fits), the result back into the serial monitor, and
# a second command while the first is still pending.
add_traceview_test(test_serialrobotcommand traceview_protocol btp::codec btp::messages)
# The catalog across sessions, against a real BTP node in the same process
# (btppeer.h): lost manifest, reflash, another robot, restarted dongle.
add_traceview_test(test_btpcatalogsession traceview_protocol btp::codec btp::messages)
add_traceview_test(test_telemetryfieldrouter traceview_protocol)
# topico 17 (assinaturas e controle de taxa): the STATUS v1/v2 payload parser
# and the reference-counted SUBSCRIBE/UNSUBSCRIBE aggregation, both pure
# protocol-layer classes -- no QWidget involved, the subscribers are opaque
# handles.
add_traceview_test(test_statusreport traceview_protocol)
add_traceview_test(test_subscriptionmanager traceview_protocol)
# Reads a .blog file (headerless, concatenated BTP Log frames -- see
# lib/protocol/logfilereader.h) -- protocol-layer only, no QWidget.
add_traceview_test(test_logfilereader traceview_protocol)
# mDNS (RFC 6762) query/response wire format (lib/ota/mdnsresolver.*) --
# pure byte-level encode/decode, no socket I/O involved (that part can only
# really be checked against a real mDNS responder on the network).
# The TraceKit recovery client (lib/ota/otaclient.*): in-flight tracking and
# the per-device coalescing that keeps a 1 Hz poll from cancelling a request
# allowed 4 seconds to answer (against TEST-NET-1, RFC 5737, unroutable), and
# a signed upload/reboot against a fake recovery on a local QTcpServer.
add_traceview_test(test_otaclient traceview_ota)
# The two places an upload is started from (OtaTab, OtaDevicePanel): restart
# into the recovery, upload, cancel, dialogs left open while devices change.
add_traceview_test(test_otainstall traceview_ota)
# Robot text made fit to show as plain text (backend/plaintext.h): ANSI
# colours from TinyShell and ESP-IDF removed, cut sequences too.
add_traceview_test(test_plaintext traceview_backend)
# The upload signature (lib/ota/otaauth.*) against TraceKit's golden vectors.
add_traceview_test(test_otaauth traceview_ota)
add_traceview_test(test_mdnsresolver traceview_ota)

# Self-update (lib/updater). Both pure logic, no live network round trip
# (see test_updatechecker.cpp's own comment, same reasoning as test_otaclient
# above): tag/version precedence and the GitHub /releases response parsing
# UpdateChecker's network callback hands off to.
add_traceview_test(test_semver traceview_updater)
add_traceview_test(test_updatechecker traceview_updater)
if((WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux") AND NOT TRACEVIEW_FLATPAK_BUILD)
    add_traceview_test(test_updateinstaller traceview_updater)
endif()
add_traceview_test(test_updatedownloader traceview_updater)
add_traceview_test(test_headlessupdate traceview_updater)
add_traceview_test(test_updatelog traceview_applog)
# Crash reporting: marker lifecycle (crashed vs clean vs update-quit) and the
# report text/folder built from a fake log.
add_traceview_test(test_sessionmarker traceview_crash)
add_traceview_test(test_crashreport traceview_crash)
# Re-runs itself as a child that crashes, then checks stack.txt (and the
# minidump on Windows) were written.
add_traceview_test(test_crashhandler traceview_crash)
# With a PDB next to it, so an MSVC run also exercises symbol resolution.
target_link_options(test_crashhandler PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/DEBUG>)

# Compile the Flatpak policy separately so ordinary Windows/Linux CI also
# exercises the managed-update guards without needing a Flatpak runtime.
add_traceview_test(test_flatpak_updater Qt6::Network traceview_applog)
target_sources(test_flatpak_updater PRIVATE
    ../lib/updater/updatechecker.cpp
    ../lib/updater/updatedownloader.cpp
    ../lib/updater/updateinstaller.cpp
    ../lib/updater/semver.cpp)
target_include_directories(test_flatpak_updater PRIVATE ../lib ../include ${CMAKE_BINARY_DIR}/generated)
target_compile_definitions(test_flatpak_updater PRIVATE TRACEVIEW_FLATPAK_BUILD)

# Diagnostics (lib/diagnostics): the two in-memory buffers behind the
# Notification History window and the BTP Traffic Monitor, the hex-dump
# formatter they share, and the seal/open round trip the monitor's Decrypt
# box performs (ChannelSeal, the same path BtpBackend uses in production).
add_traceview_test(test_notificationlog traceview_diagnostics)
add_traceview_test(test_framelog traceview_diagnostics)
add_traceview_test(test_hexdump traceview_diagnostics)
add_traceview_test(test_channelopen traceview_protocol btp::codec)
# TAREFAS_TCP_BLE_ANDROID.txt T21-T24: BtpBackend::setDirectEndpointKey() --
# a direct TCP (later BLE) session's counterpart to setHubEndpoint()
# (test_hubendpoint), narrow on purpose: only wires the channel-B key so a
# sealed reply from the robot (TERMINAL_OUT/TELEMETRY/MANIFEST_DATA/
# SUBSCRIBE_RESULT/UNSUBSCRIBE_RESULT/COMMAND_RESULT) can be opened, without
# adopting any of the hub-child role's other side effects.
add_traceview_test(test_directendpointkey traceview_protocol btp::codec)

if(TRACEVIEW_ENABLE_BLE)
    # T27/T28-T30: BleDiscoveryService's start/stop lifecycle and
    # BleTransport's own-input validation (empty address, close()/write()
    # with nothing open). Deliberately does NOT exercise a real scan or GATT
    # round trip -- that needs either real hardware (T37) or the simulated
    # peripheral layer T36 is for, neither of which exists yet. What's
    # covered here is exactly what test_tcptransport's own "can't reach real
    # hardware in CI" paths cover for TCP: the object doesn't crash or hang
    # with no adapter/peripheral behind it.
    add_traceview_test(test_bletransport traceview_ui Qt6::Bluetooth)
endif()
