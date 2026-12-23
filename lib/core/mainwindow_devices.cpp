// MainWindow, device add/remove/update, one DeviceConnection per device and its wiring.
// One of the mainwindow*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "mainwindow.h"

#include <QColor>
#include <QDateTime>
#include <QStringList>
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#include "agent/agentbridgeserver.h"
#include "backend/backend.h"
#ifdef TRACEVIEW_ENABLE_BLE
#include "blediscoveryservice.h"
#include "bletransport.h"
#endif
#include "dashboard/dashboardgrid.h"
#include "dashboard/topicsampledispatcher.h"
#include "dashboard/widgets/textboardwidget.h"
#include "debugchartswindow.h"
#include "deviceconnection.h"
#include "devices/devicesgrid.h"
#include "devices/tracekitdialog.h"
#include "diagnostics/framelog.h"
#include "diagnostics/notificationlog.h"
#include "diagram/diagramscriptruntime.h"
#include "diagram/scriptreviewdialog.h"
#include "diagram/scripttrust.h"
#include "ota/otadevicepanel.h"
#include "ota/otatab.h"
#include "preferences/appsettings.h"
#include "protocol/btpbackend.h"
#include "protocol/btpframe.h"
#include "theme/dialogpresenter.h"
#include "traceview/thememanager.h"
#include "traceview/version.h"
#include "updater/updatedownloader.h"
#include "crash/sessionmarker.h"
#ifdef TRACEVIEW_ENABLE_USB_HID
#include "usbhidmanager.h"
#endif
#if defined(TRACEVIEW_ENABLE_SERIAL) && defined(Q_OS_ANDROID)
#include "androidusbserialtransport.h"
#elif defined(TRACEVIEW_ENABLE_SERIAL)
#include "serialmanager.h"
#endif
#include "notificationtoasts.h"
#include "protocol/logseverity.h"

#include "ribbon.h"
#include <QLabel>

#include "backend/plaintext.h"

#include "mainwindow_p.h"

namespace traceview {

using namespace mainwindow_detail;

QVector<SerialPortOption> MainWindow::serialPortOptions() {
#ifdef TRACEVIEW_ENABLE_SERIAL
    return currentSerialPorts();
#else
    return {};
#endif
}

void MainWindow::onAddDevice() {
    // Drops in a placeholder mock device -- no picker dialog, same shape as
    // onAddWidget() above. DevicesGrid owns opening DeviceConfigDialog
    // itself (gear click on the new card), so renaming just happens there;
    // this slot doesn't reach into that flow.
    Device device;
    device.name = tr("New Device");
    m_devicesGrid->addDevice(device);
}

void MainWindow::updateDeviceSelectionActions() {
    const bool devicesTabHasSelection = m_devicesTabActive && m_devicesGrid->selectedCount() > 0;
    const bool otaTabHasSelection =
        m_otaTabActive && m_otaTab != nullptr && !m_otaTab->selectedDeviceId().isEmpty();
    m_removeDeviceAction->setEnabled(devicesTabHasSelection || otaTabHasSelection);
}

void MainWindow::onRemoveDeviceRequested() {
    // Both tabs share these actions (see buildRibbon()/onOpenOtaTab()), but
    // each owns its own selection state -- DevicesGrid's card selection and
    // OtaTab's row selection are entirely separate, so "remove" has to ask
    // whichever tab is actually visible rather than always going through
    // DevicesGrid::removeSelected().
    if (m_devicesTabActive) {
        m_devicesGrid->removeSelected();
    } else if (m_otaTabActive && m_otaTab != nullptr) {
        const QString id = m_otaTab->selectedDeviceId();
        if (!id.isEmpty()) {
            m_devicesGrid->removeDevice(id);
        }
    }
}

quint32 MainWindow::deviceSelfSourceId(const Device& device) const {
    // A hub-channel device's identity is its persisted target -- known even
    // while disconnected, since it is what the child was configured to talk
    // to. Everything else only becomes known live, from its own HELLO_RESULT
    // (Device::btpId, formatted "0x...." by BtpBackend).
    const Device effective = withLastResolvedTarget(effectiveDevice(device));
    if (effective.transportType == TransportType::HubChannel) {
        return effective.peerSourceId;
    }
    if (!effective.btpId.isEmpty()) {
        return quint32(effective.btpId.toULongLong(nullptr, 0));
    }
    // Not connected over a hub right now, but one of its other links is a
    // hub channel: that link's robot id is this device's id too.
    for (int i = 0; i < deviceLinkCount(device); ++i) {
        const DeviceLink link = deviceLinkAt(device, i);
        if (link.transportType == TransportType::HubChannel && link.peerSourceId != 0) {
            return link.peerSourceId;
        }
    }
    return 0;
}

void MainWindow::refreshDeviceStatusLabel() {
    // The cards' connect buttons change at the same moments as this label.
    for (const Device& device : m_devicesGrid->devices()) {
        m_devicesGrid->setDeviceConnectionWanted(device.id, deviceConnectionWanted(device.id));
    }
    if (!m_deviceStatusLabel) {
        return;
    }
    refreshHomePage();
    const QVector<Device> devices = m_devicesGrid->devices();
    if (devices.isEmpty()) {
        m_deviceStatusLabel->setText(tr("No devices configured"));
        return;
    }

    const ThemePalette& palette = ThemeManager::instance().currentTheme();
    QStringList parts;
    for (const Device& device : devices) {
        // The device card's three states: amber is open but no BTP session.
        const DeviceLinkState linkState = deviceLinkState(device);
        const QColor dotColor = (linkState == DeviceLinkState::Live)      ? palette.success
                                : (linkState == DeviceLinkState::Offline) ? palette.danger
                                                                          : palette.warning;
        const QString name = device.name.isEmpty() ? tr("(unnamed)") : device.name;
        parts.append(QString("<span style='color:%1;'>&#9679;</span> %2")
                         .arg(dotColor.name(), name.toHtmlEscaped()));
    }
    m_deviceStatusLabel->setText(parts.join("&nbsp;&nbsp;&nbsp;&nbsp;"));
}

DeviceConnection* MainWindow::createDeviceConnection(const Device& device) {
    auto* connection = new DeviceConnection(device.commType, device.transportType, this);
    connect(
        connection, &DeviceConnection::connectionStateChanged, this,
        [this, id = device.id](bool connected) {
            if (connected) {
                m_lastLinkError.remove(id);  // the next failure is news again
            }
            onDeviceConnectionStateChanged(id, connected);
        });
    // This device's script runtime's onConnectionChange(), same lookup-by-id
    // pattern as the fieldSample/terminalDataReceived hooks below.
    connect(connection, &DeviceConnection::connectionStateChanged, this,
            [this, id = device.id](bool connected) {
                if (DiagramScriptRuntime* runtime = m_scriptRuntimes.value(id)) {
                    runtime->handleConnectionChange(connected);
                }
            });

    // This device's Backend (owned by its DeviceConnection), hooked once.
    Backend* backend = connection->backend();
    connect(
        backend, &Backend::statusMessage, this,
        [this, id = device.id](const QString& text, int timeoutMs, StatusSeverity severity) {
            if (severity == StatusSeverity::Error) {
                if (m_lastSessionError.value(id) == text) {
                    return;  // already said, and no session since: the same retry failing
                }
                m_lastSessionError.insert(id, text);
            }
            postStatus(text, timeoutMs, severity, deviceName(id));
        });
    // Robot LOG records become notifications (not app log lines; the
    // device's log panel has them). Skipped: DEBG (too chatty), CMDO (the
    // command result has its own card), and timestamp/sequence 0 lines,
    // CommandClient's own, already carded through statusMessage.
    connect(backend, &Backend::logReceived, this,
            [this, id = device.id](quint64 timestampUs, quint32, quint32, quint32 sequence,
                                   quint8 severity, const QString& message) {
                if (timestampUs == 0 && sequence == 0) {
                    return;
                }
                StatusSeverity cardSeverity = StatusSeverity::Info;
                int timeoutMs = 6000;
                switch (LogSeverity(severity)) {
                    case LogSeverity::Error:
                        cardSeverity = StatusSeverity::Error;
                        timeoutMs = 10000;
                        break;
                    case LogSeverity::Warn:
                        cardSeverity = StatusSeverity::Warning;
                        timeoutMs = 8000;
                        break;
                    case LogSeverity::Info:
                    case LogSeverity::None:
                        break;
                    case LogSeverity::Debug:
                    case LogSeverity::Command:
                        return;
                }
                // A robot log line may carry ESP-IDF's colours: a card shows plain text.
                notify(plainText(message).trimmed(), timeoutMs, cardSeverity, deviceName(id));
            });
    // This device's script runtime's onStatus() -- the same statusMessage
    // signal the status bar uses, so a script sees session established/
    // failed, subscription rejections, and sendCommand() results (CommandClient
    // -> BtpBackend -> here) without a separate command-result channel.
    connect(
        backend, &Backend::statusMessage, this,
        [this, id = device.id](const QString& text, int /*timeoutMs*/, StatusSeverity severity) {
            if (DiagramScriptRuntime* runtime = m_scriptRuntimes.value(id)) {
                runtime->handleStatus(text, severity);
            }
        });
    // BTP traffic monitor taps -- every frame this device's session sends or
    // receives, and every decode failure, tagged with the device. A hub child
    // and its parent both report the child's relayed frames (once each,
    // labelled by device); acceptable for a raw inspector.
    if (auto* btp = qobject_cast<BtpBackend*>(backend)) {
        connect(btp, &BtpBackend::frameObserved, this,
                [this, id = device.id](FrameDirection direction, const BtpFrame& frame) {
                    m_frameLog->recordFrame(direction, id, deviceName(id), frame);
                });
        connect(btp, &BtpBackend::frameDecodeFailed, this,
                [this, id = device.id](const QString& reason) {
                    m_frameLog->recordDecodeError(id, deviceName(id), reason);
                });
    }
    connect(backend, &Backend::catalogChanged, this, &MainWindow::updateSubscriptionsWorkspace);
    connect(backend, &Backend::subscriptionsChanged, this, &MainWindow::updateSubscriptionsWorkspace);
    connect(backend, &Backend::statusReceived, this, &MainWindow::updateSubscriptionsWorkspace);
    // A new catalog refreshes the config editors' device options and an
    // open device dialog (DevicesGrid::notifyCatalogChanged()).
    connect(backend, &Backend::catalogChanged, this, [this, id = device.id]() {
        refreshPropertiesPanelDevices();
        m_devicesGrid->notifyCatalogChanged(id);
        // The names every widget bound to this device holds may live under
        // other ids now (another robot, a reordered firmware), and a project
        // saved with ids only can now learn its names. Queued: this resolves
        // and resubscribes, which must not re-enter the backend while it is
        // still emitting.
        QMetaObject::invokeMethod(
            this, [this]() { resolveDashboardBindings(); }, Qt::QueuedConnection);
    });
    // setDeviceIdentity(), not updateDevice() -- same reasoning as
    // onDeviceConnectionStateChanged()'s setDeviceConnected() call below: this
    // is the handshake reporting live state, not a user edit, so it must not
    // land on m_devicesGrid's undo stack.
    connect(connection, &DeviceConnection::keyRejected, this, [this, id = device.id](bool rejected) {
        m_devicesGrid->setDeviceKeyRejected(id, rejected);
    });
    connect(connection, &DeviceConnection::recoveryChanged, this,
            [this, id = device.id](const QString& address) {
                m_devicesGrid->setDeviceRecovery(id, address);
            });
    connect(connection, &DeviceConnection::tcpHostResolved, this,
            [this, id = device.id](const QString& host, const QString& address) {
                m_devicesGrid->setDeviceTcpFallbackHost(id, host, address);
            });
    connect(connection, &DeviceConnection::deviceIdentified, this,
            [this, id = device.id](const QString& btpVersion, const QString& btpId) {
                m_lastSessionError.remove(id);
                m_devicesGrid->setDeviceIdentity(id, btpVersion, btpId);
                // Direct BLE: a name or address is only a hint, each session
                // validates the robot. Re-fetched (the captured `device` is
                // old). Learned silently the first time; a different id means
                // another robot answers here, which is reported.
                if (!btpId.isEmpty()) {
                    const QVector<Device> current = m_devicesGrid->devices();
                    const auto it = std::find_if(current.begin(), current.end(),
                                                 [&id](const Device& d) { return d.id == id; });
                    if (it != current.end() &&
                        effectiveDevice(*it).transportType == TransportType::Ble) {
                        if (it->blePeerUuid.isEmpty()) {
                            m_devicesGrid->setDeviceBlePeerUuid(id, btpId);
                        } else if (it->blePeerUuid != btpId) {
                            postStatus(tr("%1: this BLE address now answers as a different robot "
                                          "(expected %2, got %3)")
                                           .arg(it->name.isEmpty() ? id : it->name, it->blePeerUuid,
                                                btpId),
                                       8000, StatusSeverity::Warning);
                        }
                    }
                    if (it != current.end() &&
                        effectiveDevice(*it).transportType == TransportType::Tcp) {
                        checkTcpPeer(*it, btpId);
                    }
                }
                // Session up or down: amber/green for the status-bar dots.
                refreshDeviceStatusLabel();
            });
    connect(connection, &DeviceConnection::deviceInfoReported, this,
            [this, id = device.id](const QVector<DeviceInfoRecord>& info) {
                m_devicesGrid->setDeviceReportedInfo(id, info);
            });
    // Surface a transport that fails to open (e.g. a Linux PermissionError).
    connect(connection, &DeviceConnection::errorOccurred, this,
            [this, connection, id = device.id](const QString& text) {
                // A device left switched off fails the same way on every
                // retry, all night long: say it once, not once per attempt
                // (each one a notification, a toast and a log line). Cleared
                // when the link comes up, so the next drop is reported.
                const auto last = m_lastLinkError.constFind(id);
                if (last == m_lastLinkError.constEnd() || *last != text) {
                    m_lastLinkError.insert(id, text);
                    postStatus(text, 6000, StatusSeverity::Warning, deviceName(id));
                }
                // The link being tried failed: the cycle moves on without
                // waiting out the rest of its window. Not while switching
                // links, nor from a connection already replaced -- closing
                // the previous link may complain too.
                if (!m_switchingDeviceLink && m_deviceConnections.value(id) == connection &&
                    !connection->isConnected()) {
                    const auto it = m_deviceLinkCyclers.find(id);
                    if (it != m_deviceLinkCyclers.end()) {
                        it->markFailed();
                    }
                }
            });
    // This device's script runtime's onDeviceInfo().
    connect(connection, &DeviceConnection::deviceInfoReported, this,
            [this, id = device.id](const QVector<DeviceInfoRecord>& info) {
                if (DiagramScriptRuntime* runtime = m_scriptRuntimes.value(id)) {
                    runtime->handleDeviceInfo(info);
                }
            });
    // Every device, since whether it publishes hub.peers is known only after
    // its manifest; non-hubs cost a hash lookup per sample. fieldSample has
    // no device id, so the lambda adds it.
    connect(backend, &Backend::fieldSample, this,
            [this, id = device.id](const TelemetryFieldBinding& binding, quint64 timestampUs,
                                   double value) {
                onHubPeerFieldSample(id, binding, timestampUs, value);
            });
    // Same "every device, in case it is a hub" reasoning: the names of the
    // robots behind a hub, for hubPeersFor() to label its peers with.
    if (auto* btp = qobject_cast<BtpBackend*>(backend)) {
        connect(btp, &BtpBackend::sourceInfoSeen, this,
                [this, id = device.id](quint32 sourceId, const QVector<DeviceInfoRecord>& info) {
                    QString name;
                    for (const DeviceInfoRecord& record : info) {
                        if (record.key == QLatin1String("name")) {
                            name = record.value.trimmed();
                            break;
                        }
                    }
                    // A robot whose name was cleared stops being labelled by
                    // the old one.
                    if (name.isEmpty()) {
                        m_hubPeerNames[id].remove(sourceId);
                    } else {
                        m_hubPeerNames[id].insert(sourceId, name);
                    }
                });
    }
    // Every sample, whichever workspace plots it -- TelemetryHistory itself
    // drops the fields no widget anywhere asked for.
    connect(backend, &Backend::fieldSample, this,
            [this, id = device.id](const TelemetryFieldBinding& binding, quint64 timestampUs,
                                   double value) {
                m_telemetryHistory.append(id, binding, timestampUs, value);
            });
    // This device's script runtime (m_scriptRuntimes, created alongside it in
    // onDeviceAdded): every telemetry sample and terminal byte the Backend
    // produces, for as long as its onTelemetry/onTerminal wants to react to
    // them.
    connect(backend, &Backend::fieldSample, this,
            [this, id = device.id](const TelemetryFieldBinding& binding, quint64 timestampUs,
                                   double value) {
                if (DiagramScriptRuntime* runtime = m_scriptRuntimes.value(id)) {
                    runtime->handleTelemetry(binding.topicId, binding.fieldId, binding.elementIndex,
                                             value, timestampUs);
                }
            });
    connect(backend, &Backend::terminalDataReceived, this,
            [this, id = device.id](const QByteArray& data) {
                if (DiagramScriptRuntime* runtime = m_scriptRuntimes.value(id)) {
                    runtime->handleTerminal(QString::fromUtf8(data));
                }
            });
    // Kept for an AI assistant to read back what the robot answered.
    connect(
        backend, &Backend::terminalDataReceived, this,
        [this, id = device.id](const QByteArray& data) { m_agentFeed.appendTerminal(id, data); });
    connect(backend, &Backend::logReceived, this,
            [this, id = device.id](quint64 timestampUs, quint32, quint32, quint32, quint8 severity,
                                   const QString& message) {
                m_agentFeed.appendLog(
                    id, {QDateTime::currentDateTime(), timestampUs, severity, plainText(message)});
            });
    return connection;
}

void MainWindow::checkTcpPeer(const Device& device, const QString& btpId) {
    const QString host = withLastResolvedTarget(effectiveDevice(device)).tcpHost;
    const bool sameHost = sameTcpHost(device.tcpPeerHost, host);
    if (sameHost && device.tcpPeerId == btpId) {
        return;
    }
    // An address is on loan: after a while another robot may have it, or a
    // fallback may lead to one. Said once, when it changes; the new robot is
    // then the known one.
    if (sameHost && !device.tcpPeerId.isEmpty()) {
        postStatus(tr("%1: a different robot now answers at %2 (expected %3, got %4)")
                       .arg(device.name.isEmpty() ? device.id : device.name, host,
                            device.tcpPeerId, btpId),
                   8000, StatusSeverity::Warning);
    }
    const KeepCleanGuard keepClean(this);  // learned, not edited
    m_devicesGrid->setDeviceTcpPeer(device.id, host, btpId);
}

DeviceConnection* MainWindow::rebuildDeviceConnection(const Device& device) {
    // The hub.peers watch holds a handle into the SubscriptionManager of the
    // backend about to be destroyed, so it cannot outlive it. Dropped rather
    // than repointed: hubPeersFor() re-resolves against the new backend's
    // catalog on its next poll anyway.
    releaseHubPeerWatch(device.id);
    // Out of the hash before it closes: closing reports the drop as a live
    // change of this device, and applyDeviceChange() would find the old type
    // still in place there and rebuild a second time, from inside this one.
    if (DeviceConnection* old = m_deviceConnections.take(device.id)) {
        old->disconnectFrom();
        // Nothing late from it may speak for the device any more.
        old->disconnect(this);
        old->backend()->disconnect(this);
        old->deleteLater();
    }
    // Same build steps onDeviceAdded() uses, so every signal connection keyed
    // by this device's id (properties panel, control widgets, ...) keeps
    // resolving through m_deviceConnections without a remove/re-add round
    // trip through the undo stack.
    DeviceConnection* connection = createDeviceConnection(device);
    m_deviceConnections.insert(device.id, connection);
    connection->setLineTerminator(device.lineTerminator);
    // Every widget and background subscription held a handle into the old
    // Backend; re-register them all against the new one.
    refreshWidgetSubscriptions();
    return connection;
}

const Device* MainWindow::findDevice(const QVector<Device>& devices, const QString& id) const {
    for (const Device& device : devices) {
        if (device.id == id) {
            return &device;
        }
    }
    return nullptr;
}

QString MainWindow::deviceName(const QString& id) const {
    const QVector<Device> devices = m_devicesGrid->devices();
    const Device* device = findDevice(devices, id);
    return device != nullptr ? device->name : QString();
}

void MainWindow::onDeviceAdded(const Device& device) {
    // One DiagramScriptRuntime per device, for its whole lifetime -- created
    // here (not lazily from onDeviceScriptRequested) so onTelemetry/
    // onTerminal start reacting immediately, before the operator has ever
    // opened the script editor. Seeded from the persisted script right away,
    // covering both a freshly added device (empty) and one loaded from a
    // project (whatever was saved).
    auto* runtime = new DiagramScriptRuntime(this);
    m_scriptRuntimes.insert(device.id, runtime);
    connect(runtime, &DiagramScriptRuntime::stateChanged, this,
            [this, id = device.id] { onDeviceScriptStateChanged(id); });
    runtime->setScript(device.script);
    connect(runtime, &DiagramScriptRuntime::sendCommandRequested, this,
            [this, id = device.id](const QString& text) {
                if (DeviceConnection* target = m_deviceConnections.value(id)) {
                    target->backend()->sendCommand(text.toUtf8());
                }
            });
    connect(runtime, &DiagramScriptRuntime::sendTerminalRequested, this,
            [this, id = device.id](const QString& text) {
                if (DeviceConnection* target = m_deviceConnections.value(id)) {
                    target->backend()->sendTerminalIn(text.toUtf8());
                }
            });

    DeviceConnection* connection = createDeviceConnection(device);
    m_deviceConnections.insert(device.id, connection);
    m_deviceLinkCyclers[device.id].restart(0, QDateTime::currentMSecsSinceEpoch());
    m_deviceLinkSignatures.insert(device.id, deviceLinksSignature(device));
    connection->setLineTerminator(device.lineTerminator);
    // A no-op if `device` has no target yet (a freshly added placeholder,
    // see onAddDevice()) -- otherwise opens now, or starts the ambient retry
    // loop, e.g. right after loading a saved project whose devices already
    // have one configured. Target is portName for Serial, usbPath for
    // UsbHid (baudRate is ignored by DeviceConnection in that case).
    if (!m_loadingProject || AppSettings::instance().autoConnectOnProjectOpen()) {
        applyDeviceTarget(connection, device);
    }
    // A hub arriving may be the parent some already-loaded child was waiting
    // for, and a child arriving needs its own parent resolved -- one call
    // covers both directions.
    reattachHubChildren();
    refreshDeviceStatusLabel();
    refreshPropertiesPanelDevices();
    refreshOtaTabDevices();
    // A background workspace may have been waiting for this device.
    syncBackgroundTelemetry(BackgroundSync::Full);
}

void MainWindow::onDeviceRemoved(const QString& id) {
    // Before take(): releaseHubPeerWatch() unsubscribes through the
    // connection, so it has to still be reachable in the hash.
    releaseHubPeerWatch(id);
    m_hubPeerNames.remove(id);
    m_hubChildOfflineTicks.remove(id);
    m_deviceLinkCyclers.remove(id);
    m_lastLinkError.remove(id);
    m_lastSessionError.remove(id);
    m_agentFeed.forget(id);
    dropLinkProbes(id);
    m_deviceLinkSignatures.remove(id);
    m_lastOtaEndpoints.remove(id);
    m_autoResolvedLinks.remove(id);
    updateHubBinding(id, QString());
    delete m_scriptRuntimes.take(id);
    DeviceConnection* connection = m_deviceConnections.take(id);
    updateSubscriptionsWorkspace();
    if (!connection) {
        return;
    }
    connection->disconnectFrom();
    connection->deleteLater();
    // DevicesGrid refuses to remove a device that still has children, so a
    // removal reaching here cannot orphan one. This still re-runs because a
    // removed CHILD leaves the hash one entry smaller and the remaining
    // children should be re-resolved against the current map rather than a
    // stale one.
    reattachHubChildren();
    refreshDeviceStatusLabel();
    refreshPropertiesPanelDevices();
    refreshOtaTabDevices();
}

void MainWindow::onDeviceUpdated(const Device& edited) {
    applyDeviceChange(edited, /*userEdit=*/true);
}

void MainWindow::onDeviceLiveStateChanged(const Device& device) {
    // As an edit (in particular reattachHubChildren(): a hub child must be
    // re-pointed the moment its parent comes up or goes down, see
    // test_hubtransport), minus dialing and lifting the config dialog's pause.
    applyDeviceChange(device, /*userEdit=*/false);
}

void MainWindow::syncDeviceScript(const QString& deviceId) {
    DiagramScriptRuntime* runtime = m_scriptRuntimes.value(deviceId);
    const QVector<Device> devices = m_devicesGrid->devices();
    const Device* device = findDevice(devices, deviceId);
    if (runtime && device) {
        runtime->syncScript(device->script);
    }
}

void MainWindow::onDeviceScriptStateChanged(const QString& deviceId) {
    const DiagramScriptRuntime* runtime = m_scriptRuntimes.value(deviceId);
    const QVector<Device> devices = m_devicesGrid->devices();
    const Device* device = findDevice(devices, deviceId);
    if (!runtime || !device) {
        return;
    }
    m_devicesGrid->setDeviceScriptOff(deviceId, runtime->isOff());
    if (runtime->state() == DiagramScriptRuntime::State::Stopped) {
        postStatus(tr("The script of \"%1\" was stopped: it froze the app for too long.")
                       .arg(device->name),
                   8000, StatusSeverity::Warning);
    }
}

QVector<Device> MainWindow::heldScriptDevices() const {
    QVector<Device> held;
    for (const Device& device : m_devicesGrid->devices()) {
        const DiagramScriptRuntime* runtime = m_scriptRuntimes.value(device.id);
        if (runtime && runtime->state() == DiagramScriptRuntime::State::Blocked) {
            held.append(device);
        }
    }
    return held;
}

void MainWindow::runHeldScripts(const QStringList& scripts, bool remember) {
    for (const Device& device : heldScriptDevices()) {
        if (!scripts.contains(device.script)) {
            continue;
        }
        if (remember) {
            ScriptTrust::accept(device.script);
        } else {
            ScriptTrust::acceptForSession(device.script);
        }
        m_scriptRuntimes.value(device.id)->setScript(device.script);
    }
}

void MainWindow::askAboutHeldScripts() {
    delete m_scriptQuestion;
    QStringList names;
    QStringList scripts;
    for (const Device& device : heldScriptDevices()) {
        names.append(device.name.isEmpty() ? device.id : device.name);
        scripts.append(device.script);
    }
    if (names.isEmpty()) {
        return;
    }
    m_scriptQuestion = new ScriptReviewDialog(names, this);
    connect(m_scriptQuestion, &QDialog::accepted, this,
            [this, scripts] { runHeldScripts(scripts, /*remember=*/true); });
    connect(m_scriptQuestion, &QDialog::finished, m_scriptQuestion, &QObject::deleteLater);
    DialogPresenter::show(m_scriptQuestion, DialogPresenter::Style::Card);
}

void MainWindow::applyDeviceChange(const Device& edited, bool userEdit) {
    // Undo, redo and update_device change the script without the editor.
    syncDeviceScript(edited.id);
    DeviceConnection* connection = m_deviceConnections.value(edited.id);
    if (!connection) {
        return;
    }
    // This also runs on every connect/disconnect (onDeviceLiveStateChanged).
    // Only an actual edit of HOW to reach the device starts over from the
    // primary link -- anything else keeps the link in use.
    Device stored = edited;
    const QByteArray signature = deviceLinksSignature(edited);
    if (m_deviceLinkSignatures.value(edited.id) != signature) {
        m_deviceLinkSignatures.insert(edited.id, signature);
        dropLinkProbes(edited.id);  // re-created next tick from the new links
        m_deviceLinkCyclers[edited.id].restart(0, QDateTime::currentMSecsSinceEpoch());
        m_devicesGrid->setDeviceActiveLink(edited.id, 0);
        stored.activeLink = 0;
    }
    const Device device = effectiveDevice(stored);
    // A live change is no request to connect: it also arrives from inside the
    // drop a Disconnect causes, and dialing then would undo it. Getting back
    // to a device that dropped by itself is the connection's own business.
    bool dial = userEdit;
    if (connection->transportType() != device.transportType) {
        dial = dial || connection->wantsConnection();  // the new one starts without it
        // DeviceConnection's Transport/Backend pair is fixed at construction
        // (deviceconnection.h) -- can't repoint a live SerialManager-backed
        // connection at a HID path or vice versa. Rebuild it in place.
        connection = rebuildDeviceConnection(device);
    }
    connection->setLineTerminator(device.lineTerminator);
    // OK / Connect in the config dialog: the user asked for THESE settings
    // now, so lift the while-editing pause before dialing them. A live
    // connect/disconnect must not: a link flapping while the dialog is open
    // would otherwise undo the pause the dialog itself put in place.
    if (userEdit) {
        connection->setReconnectPaused(false);
    }
    if (dial) {
        applyDeviceTarget(connection, device);
    }
    reattachHubChildren();
    refreshDeviceStatusLabel();
    // Renaming/reconfiguring a device changes what every widget's own
    // Device combo should show as its selected entry's label.
    refreshPropertiesPanelDevices();
    refreshOtaTabDevices();
}

bool MainWindow::deviceConnectionWanted(const QString& deviceId) const {
    const DeviceConnection* connection = m_deviceConnections.value(deviceId);
    if (connection == nullptr) {
        return false;
    }
    const auto resolved = m_autoResolvedLinks.constFind(deviceId);
    return connection->wantsConnection() ||
           (resolved != m_autoResolvedLinks.constEnd() && !deviceLinkConfigured(*resolved));
}

void MainWindow::onDeviceConnectToggleRequested(const QString& deviceId) {
    DeviceConnection* connection = m_deviceConnections.value(deviceId);
    if (!connection) {
        return;
    }
    if (deviceConnectionWanted(deviceId)) {
        m_autoResolvedLinks.remove(deviceId);  // stop looking for it, too
        dropLinkProbes(deviceId);
        connection->disconnectFrom();
        refreshDeviceStatusLabel();
        return;
    }
    const QVector<Device> devices = m_devicesGrid->devices();
    const Device* device = findDevice(devices, deviceId);
    if (device == nullptr) {
        return;
    }
    m_deviceLinkCyclers[deviceId].restart(0, QDateTime::currentMSecsSinceEpoch());
    m_lastSessionError.remove(deviceId);
    m_lastLinkError.remove(deviceId);  // a Connect the user asked for reports its failure
    if (device->activeLink != 0) {
        switchDeviceLink(deviceId, 0);  // dials it too
        return;
    }
    applyDeviceTarget(connection, *device);
    refreshDeviceStatusLabel();
}

void MainWindow::onDeviceConnectionStateChanged(const QString& deviceId, bool connected) {
    // For a hub child, "transport connected" is only "the dongle carries this
    // child's frames" -- it says nothing about the robot. Both dots (the
    // dashboard cells' and the Devices-tab card's) wait for
    // reconcileHubChildPresence(), called below on connect, to say the robot is
    // actually there; painting them green here would flash a false "live" on
    // every reconnect.
    bool isHubChild = false;
    for (const Device& d : m_devicesGrid->devices()) {
        if (d.id == deviceId) {
            isHubChild = effectiveDevice(d).transportType == TransportType::HubChannel;
            break;
        }
    }

    // Every chart/gauge/control/terminal cell currently configured for this
    // device (config()["deviceId"]) -- not just the Devices tab's own card.
    m_dashboardGrid->setDeviceConnected(deviceId, connected && !isHubChild);
    // setDeviceConnected(), not updateDevice() -- this fires from live
    // connection state (including DeviceConnection's own ambient retry
    // loop), not a user edit, so it must not land on m_devicesGrid's undo
    // stack (a connection blinking would otherwise show up as an undoable
    // "Edit Device" step, and Ctrl+Z on the Devices tab would undo a status
    // dot instead of an actual edit).
    m_devicesGrid->setDeviceConnected(deviceId, connected);
    if (!connected) {
        // A dropped connection invalidates whatever the last session's
        // HELLO_RESULT reported -- a fresh reconnect re-identifies via
        // deviceIdentified() (see onDeviceAdded()) once its own handshake
        // completes, but nothing should show a stale version/id meanwhile.
        m_devicesGrid->setDeviceIdentity(deviceId, QString(), QString());
        // Same for the device's reported source_info: a stale firmware version
        // from a previous session (or a previous device on this port) must not
        // linger. Refilled on the next manifest once reconnected.
        m_devicesGrid->setDeviceReportedInfo(deviceId, {});
        // Same for the presence verdict: back to "unknown" (amber "locating"),
        // NOT a fake "online" -- a reconnect must re-earn green from the robot's
        // frames actually arriving again, not assume it.
        m_devicesGrid->setDevicePeerState(deviceId, false, false, 0, 0, 0);
        m_hubChildOfflineTicks.remove(deviceId);
        // A no-op for a device that was disconnected on purpose.
        if (DeviceConnection* connection = m_deviceConnections.value(deviceId)) {
            connection->retrySoon();
        }
    } else {
        // A hub child coming up needs its parent's hub.peers watch, and the
        // reconcile that follows, promptly -- not on the next 1 s tick.
        syncHubPeerWatches();
        reconcileHubChildPresence();
        // Startup: the dashboard's robot came up while Home was showing --
        // take the user to the dashboard (once; see finishStartup()).
        if (m_homeAutoLeaveUntilMs > 0 && m_ribbon->currentIndex() == m_homeTabIndex &&
            QDateTime::currentMSecsSinceEpoch() < m_homeAutoLeaveUntilMs) {
            m_homeAutoLeaveUntilMs = 0;
            showDashboardTab();
        }
    }
    refreshDeviceStatusLabel();
}

}  // namespace traceview
