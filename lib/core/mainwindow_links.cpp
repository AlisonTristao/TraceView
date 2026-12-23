// MainWindow, pointing connections at their targets: hub binding, auto targets, link cycling and probes.
// One of the mainwindow*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "mainwindow.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#include "agent/agentbridgeserver.h"
#ifdef TRACEVIEW_ENABLE_BLE
#include "blediscoveryservice.h"
#include "bletransport.h"
#endif
#include "dashboard/dashboardgrid.h"
#include "dashboard/topicsampledispatcher.h"
#include "debugchartswindow.h"
#include "deviceconnection.h"
#include "devices/devicesgrid.h"
#include "diagnostics/framelog.h"
#include "diagnostics/notificationlog.h"
#include "diagram/diagramscriptruntime.h"
#include "preferences/appsettings.h"
#include "protocol/btpbackend.h"
#include "protocol/keyderivation.h"
#include "protocol/manifeststore.h"
#include "theme/dialogpresenter.h"
#include "traceview/version.h"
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

#include "applog.h"

#include "mainwindow_p.h"

namespace traceview {

using namespace mainwindow_detail;

QByteArray MainWindow::channelKeyFor(const QString& password) {
    const auto it = m_channelKeyCache.constFind(password);
    if (it != m_channelKeyCache.constEnd()) {
        return it.value();
    }
    const QByteArray key = deriveChannelKey(password);
    m_channelKeyCache.insert(password, key);
    return key;
}

void MainWindow::applyDeviceTarget(DeviceConnection* connection, const Device& requested) {
    if (connection == nullptr) {
        return;
    }
    if (m_loadingProject && !AppSettings::instance().autoConnectOnProjectOpen()) {
        return;
    }
    // An automatic link dials whatever its robot name resolves to right now;
    // retryAutoTargets() dials again when that changes (a robot found, a port
    // moved). Nothing resolved is written back into the device.
    const Device resolved = resolveAutoTarget(requested);
    const Device& device = resolved;
    if (requested.autoTarget) {
        m_autoResolvedLinks.insert(requested.id, deviceLinkAt(resolved, 0));
    } else {
        m_autoResolvedLinks.remove(requested.id);
    }
    if (device.transportType == TransportType::HubChannel) {
        // A child addresses its robot by source_id, never by the channel
        // index the dongle publishes -- that index is a display label in
        // arrival order and is not stable across a dongle reboot (see
        // Device::peerSourceId). A parent that does not exist yet resolves to
        // nullptr here, which connectVia() reads as "not configured";
        // reattachHubChildren() runs again once it does exist.
        DeviceConnection* parent = m_deviceConnections.value(device.parentDeviceId);
        connection->connectVia(parent, hubChannelSourceId(device.id), device.peerSourceId,
                               channelKeyFor(device.peerPassword));

        // Tells the hub where this child's traffic goes: a BTP header has no
        // destination, so the dongle learns it out of band (its HubRegistry).
        // Unbound, a child's commands run on the dongle itself. HubBinder
        // re-sends the table on each session (the dongle keeps it in RAM).
        if (parent != nullptr && device.peerSourceId != 0) {
            if (auto* parentBackend = qobject_cast<BtpBackend*>(parent->backend())) {
                parentBackend->bindHubChild(hubChannelSourceId(device.id), device.peerSourceId);
            }
            updateHubBinding(device.id, device.parentDeviceId);
        } else {
            updateHubBinding(device.id, QString());
        }
        return;
    }
    updateHubBinding(device.id, QString());
    dialDirectTarget(connection, device);
}

void MainWindow::updateHubBinding(const QString& childId, const QString& parentId) {
    const QString stale = m_hubBindings.rebind(childId, parentId);
    if (stale.isEmpty()) {
        return;
    }
    if (DeviceConnection* oldParent = m_deviceConnections.value(stale)) {
        if (auto* backend = qobject_cast<BtpBackend*>(oldParent->backend())) {
            backend->unbindHubChild(hubChannelSourceId(childId));
        }
    }
}

void MainWindow::dialDirectTarget(DeviceConnection* connection, const Device& device) {
    if (device.transportType == TransportType::Tcp) {
        // Same channel-B password as a hub child (Device::peerPassword) --
        // the user's own decision: one password per device covers hub, TCP
        // and, later, BLE. See BtpBackend::setDirectEndpointKey()'s comment
        // for why this is NOT routed through setHubEndpoint()/connectVia().
        connection->connectToTcp(device.tcpHost, device.tcpPort,
                                 channelKeyFor(device.peerPassword), device.tcpFallbackHost);
        return;
    }
    if (device.transportType == TransportType::Ble) {
        // Same one-password-per-device channel-B key as Tcp above
        // (Device::peerPassword). connectToBle() itself no-ops without
        // TRACEVIEW_ENABLE_BLE (no BleTransport exists in that
        // configuration -- see deviceconnection.cpp's constructor), so no
        // build-time guard is needed here.
        connection->connectToBle(device.bleAddress, channelKeyFor(device.peerPassword));
        return;
    }
    const QString target =
        device.transportType == TransportType::UsbHid ? device.usbPath : device.portName;
    connection->connectTo(target, device.baudRate);
}

LinkDirectory MainWindow::linkDirectory(TransportType forType) {
    LinkDirectory directory;
    if (forType == TransportType::Serial) {
#ifdef TRACEVIEW_ENABLE_SERIAL
        // Several auto devices and link probes ask within the same 1 s tick,
        // and a port enumeration (SetupAPI + registry on Windows) is slow
        // enough to stutter the UI. One list serves them all for a short
        // while; the config dialog's picker still enumerates fresh
        // (serialPortOptions()).
        static QVector<SerialPortOption> cachedPorts;
        static QElapsedTimer cachedAt;
        constexpr qint64 kPortListMaxAgeMs = 1500;
        if (!cachedAt.isValid() || cachedAt.elapsed() > kPortListMaxAgeMs) {
            cachedPorts = currentSerialPorts();
            cachedAt.start();
        }
        directory.ports = cachedPorts;
#endif
        return directory;
    }
    if (forType != TransportType::HubChannel) {
        return directory;
    }
    // Every connected device that is not itself a hub channel may be a hub;
    // hubPeersFor() reports nothing for one that is not (no hub.peers topic).
    const QVector<Device> devices = m_devicesGrid->devices();
    for (const Device& candidate : devices) {
        if (effectiveDevice(candidate).transportType == TransportType::HubChannel) {
            continue;
        }
        DeviceConnection* connection = m_deviceConnections.value(candidate.id);
        if (connection == nullptr || !connection->isConnected()) {
            continue;
        }
        const QVector<HubPeer> peers = hubPeersFor(candidate.id);
        for (const HubPeer& peer : peers) {
            directory.hubPeers.append({candidate.id, peer});
        }
    }
    return directory;
}

Device MainWindow::resolveAutoTarget(const Device& effective) {
    if (!effective.autoTarget) {
        return effective;
    }
    const DeviceLink link = deviceLinkAt(effective, 0);
#ifdef TRACEVIEW_ENABLE_BLE
    // A Bluetooth link switched to Automatic keeps the address it was set to
    // by hand. Until a lookup in this run finds the robot by name, that
    // address is the best guess at where the name lives (see
    // BleTransport::cachedAddressForName()).
    if (link.transportType == TransportType::Ble &&
        BleTransport::isPlatformAddress(link.bleAddress)) {
        BleTransport::rememberAddressForName(effective.robotName, link.bleAddress);
    }
#endif
    const LinkDirectory directory =
        linkNeedsDirectory(link) ? linkDirectory(link.transportType) : LinkDirectory{};
    return deviceWithLink(effective, resolveLinkByName(effective.robotName, link, directory));
}

Device MainWindow::withLastResolvedTarget(const Device& effective) const {
    if (!effective.autoTarget) {
        return effective;
    }
    const auto it = m_autoResolvedLinks.constFind(effective.id);
    if (it == m_autoResolvedLinks.constEnd() || it->transportType != effective.transportType) {
        return effective;
    }
    return deviceWithLink(effective, *it);
}

void MainWindow::retryAutoTargets() {
    if (m_autoResolvedLinks.isEmpty()) {
        return;
    }
    bool anyApplied = false;
    const QVector<Device> devices = m_devicesGrid->devices();
    for (const Device& stored : devices) {
        const auto it = m_autoResolvedLinks.constFind(stored.id);
        if (it == m_autoResolvedLinks.constEnd()) {
            continue;
        }
        DeviceConnection* connection = m_deviceConnections.value(stored.id);
        const Device effective = effectiveDevice(stored);
        if (connection == nullptr || connection->reconnectPaused() || !effective.autoTarget) {
            continue;
        }
        // Still looking for the robot, or dialed but not live: look again.
        // A live link, or one the user disconnected, is left alone.
        const bool searching = !deviceLinkConfigured(*it);
        if (!searching && (!connection->wantsConnection() ||
                           deviceLinkState(stored) == DeviceLinkState::Live)) {
            continue;
        }
        const DeviceLink now = deviceLinkAt(resolveAutoTarget(effective), 0);
        if (!deviceLinkConfigured(now) || sameLinkTarget(now, *it)) {
            continue;
        }
        const QString name = stored.name.isEmpty() ? stored.id : stored.name;
        postStatus(tr("%1: found at %2").arg(name, deviceLinkSummary(now)), 4000,
                   StatusSeverity::Info, name);
        applyDeviceTarget(connection, effective);
        anyApplied = true;
    }
    if (anyApplied) {
        // A hub child that just found its robot has a new source_id.
        refreshDeviceStatusLabel();
        refreshPropertiesPanelDevices();
    }
}

#ifdef TRACEVIEW_ENABLE_BLE
void MainWindow::onBleScanToggled(bool start) {
    if (!start) {
        // deleteLater(), not delete: this can run from inside a signal
        // handler chain started by the discovery agent itself (the dialog's
        // Scan button toggling off, or handleConfigRequested()'s
        // unconditional stop after exec() returns -- see its own comment).
        if (m_bleDiscovery != nullptr) {
            m_bleDiscovery->deleteLater();
            m_bleDiscovery = nullptr;
        }
        return;
    }

    // Each scan starts with a clean list, so stale robots do not linger.
    m_bleDiscoveredDevices.clear();
    if (m_bleDiscovery == nullptr) {
        m_bleDiscovery = new BleDiscoveryService(this);
        connect(m_bleDiscovery, &BleDiscoveryService::deviceDiscovered, this,
                [this](const BleDiscoveryService::DiscoveredDevice& found) {
                    for (const auto& [name, address] : m_bleDiscoveredDevices) {
                        Q_UNUSED(name);
                        if (address == found.address) {
                            return;
                        }
                    }
                    m_bleDiscoveredDevices.append({found.name, found.address});
                });
        connect(
            m_bleDiscovery, &BleDiscoveryService::errorOccurred, this,
            [this](const QString& message) { postStatus(message, 6000, StatusSeverity::Warning); });
    }
    m_bleDiscovery->start();
}
#endif

void MainWindow::reattachHubChildren() {
    const QVector<Device> devices = m_devicesGrid->devices();
    for (const Device& stored : devices) {
        const Device device = effectiveDevice(stored);
        if (device.transportType != TransportType::HubChannel) {
            continue;
        }
        DeviceConnection* connection = m_deviceConnections.value(device.id);
        if (connection != nullptr && !connection->switchedOff()) {
            applyDeviceTarget(connection, device);
        }
    }
}

void MainWindow::switchDeviceLink(const QString& deviceId, int index) {
    const QVector<Device> devices = m_devicesGrid->devices();
    const Device* stored = findDevice(devices, deviceId);
    DeviceConnection* connection = m_deviceConnections.value(deviceId);
    if (stored == nullptr || connection == nullptr) {
        return;
    }
    if (index < 0 || index >= deviceLinkCount(*stored)) {
        index = 0;
    }
    // The probe on `index` (if any) holds the very port/robot the device's
    // own connection is about to dial; the rest are re-created next tick
    // around the new link in use.
    dropLinkProbes(deviceId);
    // Live state, not an edit -- no undo step (same as setDeviceConnected()).
    m_devicesGrid->setDeviceActiveLink(deviceId, index);
    Device device = *stored;
    device.activeLink = index;
    const Device effective = effectiveDevice(device);

    m_switchingDeviceLink = true;
    if (connection->transportType() != effective.transportType) {
        connection = rebuildDeviceConnection(effective);
    } else {
        connection->disconnectFrom();
    }
    m_switchingDeviceLink = false;
    const QString name = device.name.isEmpty() ? deviceId : device.name;
    postStatus(tr("%1: trying %2")
                   .arg(name, deviceLinkSummary(deviceLinkAt(device, index), device.robotName)),
               4000, StatusSeverity::Info, name);
    applyDeviceTarget(connection, effective);
    // This device may be a hub parent (its children follow it) or itself a
    // child now (it needs its bind issued).
    reattachHubChildren();
    refreshDeviceStatusLabel();
}

void MainWindow::tickDeviceLinkCycles() {
    retryAutoTargets();
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const QVector<Device> devices = m_devicesGrid->devices();
    for (const Device& device : devices) {
        const int count = deviceLinkCount(device);
        if (count < 2) {
            continue;  // one way to connect: DeviceConnection's own retry loop is all there is
        }
        DeviceConnection* connection = m_deviceConnections.value(device.id);
        if (connection == nullptr) {
            continue;
        }
        QVector<bool> usable(count);
        for (int i = 0; i < count; ++i) {
            const DeviceLink link = deviceLinkAt(device, i);
            usable[i] = deviceLinkUsable(device, link);
        }
        // An automatic link that resolved to nothing dialed an empty target,
        // which DeviceConnection reads as "offline" -- but the user still
        // wants the robot (a disconnect drops m_autoResolvedLinks), so the
        // next link must get its turn rather than the cycle stalling here.
        const auto resolvedIt = m_autoResolvedLinks.constFind(device.id);
        const bool unresolved = resolvedIt != m_autoResolvedLinks.constEnd() &&
                                !deviceLinkConfigured(*resolvedIt);
        // Not wanted: the user disconnected it, or its config dialog is open
        // (reconnects are paused while editing). Either way, not our move.
        const bool wanted =
            (connection->wantsConnection() || unresolved) && !connection->reconnectPaused();
        const bool live = deviceLinkState(device) == DeviceLinkState::Live;
        updateLinkProbes(device, wanted && !live);
        // Every direct link but the one in use has a probe of its own, so the
        // device's own connection only rotates through what no probe can
        // cover: hub channels, which ride their parent's connection.
        QVector<bool> rotatable(count);
        for (int i = 0; i < count; ++i) {
            rotatable[i] = usable.at(i) &&
                           (i == device.activeLink ||
                            deviceLinkAt(device, i).transportType == TransportType::HubChannel);
        }
        const int next =
            m_deviceLinkCyclers[device.id].tick(rotatable, wanted, live, nowMs, unresolved);
        if (next >= 0) {
            switchDeviceLink(device.id, next);
        }
    }
}

void MainWindow::updateLinkProbes(const Device& device, bool searching) {
    if (!searching) {
        dropLinkProbes(device.id);
        return;
    }
    QHash<int, LinkProbe>& probes = m_linkProbes[device.id];
    const int count = deviceLinkCount(device);
    for (int i = 0; i < count; ++i) {
        const DeviceLink link = deviceLinkAt(device, i);
        const bool probed = i != device.activeLink && deviceLinkUsable(device, link) &&
                            link.transportType != TransportType::HubChannel;
        // An automatic link probes whatever its name resolves to right now,
        // and nothing while it resolves to nothing.
        const Device resolved = probed ? resolveAutoTarget(deviceWithLink(device, link)) : Device{};
        const DeviceLink target = deviceLinkAt(resolved, 0);
        const auto existing = probes.find(i);
        if (existing != probes.end()) {
            if (probed && deviceLinkConfigured(target) &&
                sameLinkTarget(existing->target, target)) {
                continue;
            }
            existing->connection->disconnectFrom();
            existing->connection->deleteLater();
            probes.erase(existing);
        }
        if (!probed || !deviceLinkConfigured(target)) {
            continue;
        }
        // Deliberately none of createDeviceConnection()'s wiring: a probe is
        // silent (no status messages, no telemetry) and only ever reports
        // back that its session came up.
        auto* connection = new DeviceConnection(device.commType, target.transportType, this);
        connection->setLineTerminator(device.lineTerminator);
        connect(connection, &DeviceConnection::connectionPhaseChanged, this,
                [this, id = device.id, i](ConnectionPhase phase) {
                    if (phase == ConnectionPhase::Ready) {
                        // Queued: the winner is torn down from there, and
                        // must not be deleted inside its own signal.
                        QMetaObject::invokeMethod(
                            this, [this, id, i] { onLinkProbeReady(id, i); },
                            Qt::QueuedConnection);
                    }
                });
        probes.insert(i, {connection, target});
        qCInfo(lcConnection) << "probing" << deviceLinkSummary(target) << "for" << device.id;
        dialDirectTarget(connection, resolved);
    }
    if (probes.isEmpty()) {
        m_linkProbes.remove(device.id);
    }
}

void MainWindow::dropLinkProbes(const QString& deviceId) {
    const QHash<int, LinkProbe> probes = m_linkProbes.take(deviceId);
    for (const LinkProbe& probe : probes) {
        probe.connection->disconnectFrom();
        probe.connection->deleteLater();
    }
}

void MainWindow::onLinkProbeReady(const QString& deviceId, int index) {
    const auto it = m_linkProbes.constFind(deviceId);
    if (it == m_linkProbes.constEnd() || !it->contains(index)) {
        return;  // dropped meanwhile: the device came up some other way
    }
    // The winner is closed too and the device's own connection dials the
    // same link: that connection carries every widget, subscription and
    // script hook, and a probe carries none. One more handshake on a link
    // just proven to work is the whole cost.
    m_deviceLinkCyclers[deviceId].restart(index, QDateTime::currentMSecsSinceEpoch());
    switchDeviceLink(deviceId, index);
}

}  // namespace traceview
