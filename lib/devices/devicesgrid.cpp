#include "devicesgrid.h"

#include <algorithm>

#include <QJsonArray>
#include <QResizeEvent>
#include <QStringList>
#include <QTimer>
#include <QUuid>

#include "devicecard.h"
#include "devicecommands.h"
#include "deviceconfigdialog.h"
#include "theme/dialogpresenter.h"

namespace traceview {

namespace {
// Same spacing scale as DashboardGrid::gutter() (see kGutterFraction/
// kMinGutter/kMaxGutter in dashboard/dashboardgrid_p.h), kept as a separate
// copy since this widget doesn't depend on the dashboard library.
constexpr double kGutterFraction = 0.01;
constexpr int kMinGutter = 8;
constexpr int kMaxGutter = 32;
}  // namespace

DevicesGrid::DevicesGrid(QWidget* parent) : QWidget(parent), m_undoStack(new QUndoStack(this)) {}

QString DevicesGrid::addDevice(const Device& device) {
    Device toAdd = device;
    if (toAdd.id.isEmpty()) {
        toAdd.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    m_undoStack->push(new AddDeviceCommand(this, toAdd, m_devices.size()));
    return toAdd.id;
}

QStringList DevicesGrid::childDeviceIds(const QString& id) const {
    QStringList children;
    if (id.isEmpty()) {
        return children;
    }
    for (const Device& device : m_devices) {
        // Any of its links riding `id` makes it a child -- deleting the hub
        // would leave that link pointing at nothing.
        for (int i = 0; i < deviceLinkCount(device); ++i) {
            const DeviceLink link = deviceLinkAt(device, i);
            if (link.transportType == TransportType::HubChannel && link.parentDeviceId == id) {
                children.append(device.id);
                break;
            }
        }
    }
    return children;
}

void DevicesGrid::removeDevice(const QString& id) {
    const int idx = indexOfDevice(id);
    if (idx < 0) {
        return;
    }

    // Refuse to delete a hub other devices ride, rather than cascade and
    // silently lose its robots and their bindings.
    const QStringList children = childDeviceIds(id);
    if (!children.isEmpty()) {
        QStringList names;
        for (const QString& childId : children) {
            const int childIdx = indexOfDevice(childId);
            if (childIdx < 0) {
                continue;
            }
            const Device& child = m_devices.at(childIdx);
            names.append(child.name.isEmpty() ? childId : child.name);
        }
        emit removeBlockedByChildren(id, names);
        return;
    }

    m_undoStack->push(new RemoveDeviceCommand(this, m_devices.at(idx), idx));
}

void DevicesGrid::updateDevice(const Device& device) {
    const int idx = indexOfDevice(device.id);
    if (idx < 0) {
        return;
    }
    m_undoStack->push(new UpdateDeviceCommand(this, m_devices.at(idx), device));
}

void DevicesGrid::setDeviceConnected(const QString& id, bool connected) {
    const int idx = indexOfDevice(id);
    if (idx < 0 || m_devices[idx].connected == connected) {
        return;
    }
    m_devices[idx].connected = connected;
    refreshCard(idx);
    emit deviceLiveStateChanged(m_devices[idx]);
}

void DevicesGrid::setDeviceConnectionWanted(const QString& id, bool wanted) {
    const int idx = indexOfDevice(id);
    if (idx >= 0) {
        m_cards[idx]->setConnectionWanted(wanted);
    }
}

void DevicesGrid::setDeviceKeyRejected(const QString& id, bool rejected) {
    const int idx = indexOfDevice(id);
    if (idx < 0 || m_devices[idx].keyRejected == rejected) {
        return;
    }
    m_devices[idx].keyRejected = rejected;
    refreshCard(idx);
    emit deviceLiveStateChanged(m_devices[idx]);
}

void DevicesGrid::setDeviceRecovery(const QString& id, const QString& address) {
    const int idx = indexOfDevice(id);
    if (idx < 0 || m_devices[idx].recoveryAddress == address) {
        return;
    }
    m_devices[idx].recoveryAddress = address;
    refreshCard(idx);
    emit deviceLiveStateChanged(m_devices[idx]);
}

void DevicesGrid::setDeviceTcpFallbackHost(const QString& id, const QString& host,
                                           const QString& address) {
    const int idx = indexOfDevice(id);
    if (idx < 0 || address.isEmpty() || tcpFallbackFor(m_devices[idx], host) == address) {
        return;
    }
    m_devices[idx].tcpFallbackHost = address;
    m_devices[idx].tcpFallbackOwner = host;
    emit deviceLiveStateChanged(m_devices[idx]);
}

void DevicesGrid::setDeviceTcpPeer(const QString& id, const QString& host, const QString& peerId) {
    const int idx = indexOfDevice(id);
    if (idx < 0) {
        return;
    }
    m_devices[idx].tcpPeerHost = host;
    m_devices[idx].tcpPeerId = peerId;
}

void DevicesGrid::setDeviceIdentity(const QString& id, const QString& btpVersion,
                                    const QString& btpId) {
    const int idx = indexOfDevice(id);
    if (idx < 0 || (m_devices[idx].btpVersion == btpVersion && m_devices[idx].btpId == btpId)) {
        return;
    }
    m_devices[idx].btpVersion = btpVersion;
    m_devices[idx].btpId = btpId;
    refreshCard(idx);
    emit deviceLiveStateChanged(m_devices[idx]);
}

void DevicesGrid::setDeviceActiveLink(const QString& id, int activeLink) {
    const int idx = indexOfDevice(id);
    if (idx < 0 || m_devices[idx].activeLink == activeLink) {
        return;
    }
    m_devices[idx].activeLink = activeLink;
    refreshCard(idx);
}

void DevicesGrid::setDeviceBlePeerUuid(const QString& id, const QString& peerUuid) {
    const int idx = indexOfDevice(id);
    if (idx < 0 || peerUuid.isEmpty() || !m_devices[idx].blePeerUuid.isEmpty()) {
        return;
    }
    m_devices[idx].blePeerUuid = peerUuid;
    refreshCard(idx);
    emit deviceLiveStateChanged(m_devices[idx]);
}

void DevicesGrid::setDevicePeerState(const QString& id, bool peerOnline, bool peerPresenceKnown,
                                    quint32 peerBootId, qint8 peerRssi, quint32 peerRttMs) {
    const int idx = indexOfDevice(id);
    if (idx < 0 || (m_devices[idx].peerOnline == peerOnline &&
                    m_devices[idx].peerPresenceKnown == peerPresenceKnown &&
                    m_devices[idx].peerBootId == peerBootId &&
                    m_devices[idx].peerRssi == peerRssi && m_devices[idx].peerRttMs == peerRttMs)) {
        return;
    }
    m_devices[idx].peerOnline = peerOnline;
    m_devices[idx].peerPresenceKnown = peerPresenceKnown;
    m_devices[idx].peerBootId = peerBootId;
    m_devices[idx].peerRssi = peerRssi;
    m_devices[idx].peerRttMs = peerRttMs;
    refreshCard(idx);
    // Deliberately no emit deviceUpdated() -- see the header. MainWindow reads
    // devices() directly in reconcileHubChildPresence(); nothing else needs a
    // push for this.
}

void DevicesGrid::setDeviceReportedInfo(const QString& id, const QVector<DeviceInfoRecord>& info) {
    const int idx = indexOfDevice(id);
    if (idx < 0) {
        return;
    }
    const QVector<DeviceInfoRecord>& current = m_devices[idx].reportedInfo;
    const bool same = current.size() == info.size() &&
                      std::equal(current.begin(), current.end(), info.begin(),
                                 [](const DeviceInfoRecord& a, const DeviceInfoRecord& b) {
                                     return a.key == b.key && a.label == b.label && a.value == b.value;
                                 });
    if (same) {
        return;
    }
    m_devices[idx].reportedInfo = info;
    refreshCard(idx);
    // No emit deviceUpdated() -- see the header (same reason as
    // setDevicePeerState). The open config dialog gets it via the dedicated
    // signal below instead.
    emit deviceReportedInfoChanged(id);
}

void DevicesGrid::setCachedDescriptionProvider(
    std::function<CachedDeviceDescription(const QString&)> provider) {
    m_cachedDescriptionProvider = std::move(provider);
    for (int i = 0; i < m_cards.size(); ++i) {
        refreshCard(i);
    }
}

void DevicesGrid::refreshCard(int idx) {
    const Device& device = m_devices[idx];
    // Only looked up while nothing live is there to show -- the card ignores
    // it otherwise, and a connected device refreshes often (peer state).
    m_cards[idx]->setCachedInfo(device.reportedInfo.isEmpty() && m_cachedDescriptionProvider
                                    ? m_cachedDescriptionProvider(device.id).info
                                    : QVector<DeviceInfoRecord>());
    m_cards[idx]->setDevice(device);
}

void DevicesGrid::setDeviceScriptOff(const QString& id, bool off) {
    const int idx = indexOfDevice(id);
    if (idx >= 0) {
        m_cards[idx]->setScriptOff(off);
    }
}

void DevicesGrid::notifyCatalogChanged(const QString& id) {
    emit deviceCatalogChanged(id);
}

void DevicesGrid::applyInsertDevice(const Device& device, int index) {
    const int clampedIndex = qBound(0, index, m_devices.size());
    // Nothing is connected yet, whatever the snapshot of a removed device says.
    Device inserted = device;
    copyLiveState(inserted, Device{});
    m_devices.insert(clampedIndex, inserted);

    auto* card = new DeviceCard(this);
    connect(card, &DeviceCard::configRequested, this, &DevicesGrid::handleConfigRequested);
    connect(card, &DeviceCard::selectRequested, this, &DevicesGrid::handleCardSelectRequested);
    connect(card, &DeviceCard::connectToggleRequested, this, &DevicesGrid::connectToggleRequested);
    connect(card, &DeviceCard::scriptRequested, this, &DevicesGrid::scriptRequested);
    connect(card, &DeviceCard::toolsRequested, this, &DevicesGrid::toolsRequested);
    card->show();
    m_cards.insert(clampedIndex, card);
    refreshCard(clampedIndex);

    relayout();
    emit deviceAdded(inserted);
}

void DevicesGrid::applyRemoveDeviceById(const QString& id) {
    const int idx = indexOfDevice(id);
    if (idx < 0) {
        return;
    }
    DeviceCard* card = m_cards.at(idx);
    m_devices.removeAt(idx);
    m_cards.removeAt(idx);
    card->deleteLater();

    if (m_selectedId == id) {
        m_selectedId.clear();
        emit selectionChanged();
    }

    relayout();  // re-flows every following card into the gap left behind
    emit deviceRemoved(id);
}

void DevicesGrid::applyUpdateDevice(const Device& device, const Device& replaced) {
    const int idx = indexOfDevice(device.id);
    if (idx < 0) {
        return;
    }
    const Device current = m_devices.at(idx);
    Device updated = device;
    copyLiveState(updated, current);
    if (device.tcpFallbackHost == replaced.tcpFallbackHost &&
        device.tcpFallbackOwner == replaced.tcpFallbackOwner) {
        updated.tcpFallbackHost = current.tcpFallbackHost;
        updated.tcpFallbackOwner = current.tcpFallbackOwner;
    }
    updated.tcpPeerId = current.tcpPeerId;
    updated.tcpPeerHost = current.tcpPeerHost;
    if (device.blePeerUuid == replaced.blePeerUuid) {
        updated.blePeerUuid = current.blePeerUuid;
    }
    m_devices[idx] = updated;
    refreshCard(idx);
    emit deviceUpdated(updated);
}

void DevicesGrid::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    relayout();
}

int DevicesGrid::gutter() const {
    return qBound(kMinGutter, qRound(qMin(width(), height()) * kGutterFraction), kMaxGutter);
}

void DevicesGrid::relayout() {
    if (m_cards.isEmpty()) {
        return;
    }

    const int g = gutter();
    const int cardW = kDeviceCardSize.width();
    const int cardH = kDeviceCardSize.height();
    const int pitchW = cardW + g;
    const int pitchH = cardH + g;
    // Margin `g`, then cards of cardW each followed by a gutter `g`.
    const int available = qMax(0, width() - g);
    const int itemsPerRow = qMax(1, available / pitchW);

    for (int i = 0; i < m_cards.size(); ++i) {
        const int row = i / itemsPerRow;
        const int col = i % itemsPerRow;
        const int x = g + col * pitchW;
        const int y = g + row * pitchH;
        m_cards[i]->setGeometry(x, y, cardW, cardH);
    }
}

int DevicesGrid::indexOfDevice(const QString& id) const {
    for (int i = 0; i < m_devices.size(); ++i) {
        if (m_devices[i].id == id) {
            return i;
        }
    }
    return -1;
}

void DevicesGrid::handleConfigRequested(const QString& deviceId) {
    const int idx = indexOfDevice(deviceId);
    if (idx < 0) {
        return;
    }
    DeviceConfigDialog dialog(m_devices[idx], this);
    if (m_portListProvider) {
        dialog.setAvailablePorts(m_portListProvider());
        connect(&dialog, &DeviceConfigDialog::refreshPortsRequested, &dialog,
                [this, &dialog]() { dialog.setAvailablePorts(m_portListProvider()); });
    }
    if (m_usbDeviceListProvider) {
        dialog.setAvailableUsbDevices(m_usbDeviceListProvider());
        connect(&dialog, &DeviceConfigDialog::refreshUsbDevicesRequested, &dialog,
                [this, &dialog]() { dialog.setAvailableUsbDevices(m_usbDeviceListProvider()); });
    }
    // Possible hub parents: every device but this one and hub channels (no
    // nesting, so no cycles).
    {
        QVector<QPair<QString, QString>> parents;
        for (const Device& candidate : m_devices) {
            if (candidate.id == m_devices[idx].id ||
                candidate.transportType == TransportType::HubChannel) {
                continue;
            }
            parents.append({candidate.id, candidate.name});
        }
        dialog.setAvailableParentDevices(parents);
    }
    if (m_cachedDescriptionProvider) {
        const CachedDeviceDescription cached = m_cachedDescriptionProvider(m_devices[idx].id);
        dialog.setCachedDescription(cached.topics, cached.info);
    }
    if (m_topicCatalogProvider) {
        dialog.setCatalogTopics(m_topicCatalogProvider(m_devices[idx].id));
    }
    // Hub peers: polled while the dialog is open (they arrive over
    // telemetry, and the chosen hub may change).
    if (m_hubPeerListProvider) {
        dialog.setAvailableHubPeers(m_hubPeerListProvider(dialog.currentParentDeviceId()));
        auto* hubPeerTimer = new QTimer(&dialog);
        hubPeerTimer->setInterval(1000);
        connect(hubPeerTimer, &QTimer::timeout, &dialog, [this, &dialog]() {
            dialog.setAvailableHubPeers(m_hubPeerListProvider(dialog.currentParentDeviceId()));
        });
        hubPeerTimer->start();
    }
    // BLE scan results, polled the same way.
    if (m_bleScanToggleHandler) {
        connect(&dialog, &DeviceConfigDialog::scanBleRequested, &dialog,
                [this](bool start) { m_bleScanToggleHandler(start); });
    }
    if (m_bleDeviceListProvider) {
        auto* bleScanTimer = new QTimer(&dialog);
        bleScanTimer->setInterval(500);
        connect(bleScanTimer, &QTimer::timeout, &dialog, [this, &dialog]() {
            const QVector<QPair<QString, QString>> found = m_bleDeviceListProvider();
            for (const auto& [name, address] : found) {
                dialog.addDiscoveredBleDevice(name, address);
            }
        });
        bleScanTimer->start();
    }
    // Connect: apply as on OK, dialog stays open; the result comes back
    // through the listeners below.
    connect(&dialog, &DeviceConfigDialog::applyRequested, &dialog,
            [this, &dialog]() { updateDevice(dialog.result()); });
    // Mirrors live state into the open dialog.
    const auto mirrorIntoDialog = [this, &dialog, deviceId](const Device& device) {
        if (device.id != deviceId) {
            return;
        }
        dialog.setConnectionStatus(device.connected);
        dialog.setReportedIdentity(device.btpVersion, device.btpId);
        dialog.setReportedInfo(device.reportedInfo);
        dialog.setTcpFallback(device.tcpFallbackHost, device.tcpFallbackOwner);
        if (m_topicCatalogProvider) {
            dialog.setCatalogTopics(m_topicCatalogProvider(deviceId));
        }
    };
    connect(this, &DevicesGrid::deviceUpdated, &dialog, mirrorIntoDialog);
    connect(this, &DevicesGrid::deviceLiveStateChanged, &dialog, mirrorIntoDialog);
    // source_info arrives later and does not emit deviceUpdated.
    connect(this, &DevicesGrid::deviceReportedInfoChanged, &dialog,
            [this, &dialog, deviceId](const QString& id) {
                if (id != deviceId) {
                    return;
                }
                const int idx = indexOfDevice(deviceId);
                if (idx >= 0) {
                    dialog.setReportedInfo(m_devices[idx].reportedInfo);
                }
            });
    // The catalog arrives after the handshake; a separate signal so
    // MainWindow::onDeviceUpdated is not re-triggered.
    connect(this, &DevicesGrid::deviceCatalogChanged, &dialog,
            [this, &dialog, deviceId](const QString& id) {
                if (id != deviceId || !m_topicCatalogProvider) {
                    return;
                }
                dialog.setCatalogTopics(m_topicCatalogProvider(deviceId));
            });
    emit configDialogActiveChanged(deviceId, true);
    const int dialogResult = DialogPresenter::exec(dialog, DialogPresenter::Style::Page);
    emit configDialogActiveChanged(deviceId, false);
    // Never leave a scan running; stop() is a no-op when stopped.
    if (m_bleScanToggleHandler) {
        m_bleScanToggleHandler(false);
    }
    if (dialogResult == QDialog::Accepted) {
        updateDevice(dialog.result());
    }
}

void DevicesGrid::handleCardSelectRequested(const QString& deviceId) {
    if (m_selectedId == deviceId) {
        return;
    }
    const int previousIdx = indexOfDevice(m_selectedId);
    if (previousIdx >= 0) {
        m_cards[previousIdx]->setSelected(false);
    }
    m_selectedId = deviceId;
    const int idx = indexOfDevice(deviceId);
    if (idx >= 0) {
        m_cards[idx]->setSelected(true);
    }
    emit selectionChanged();
}

void DevicesGrid::removeSelected() {
    if (m_selectedId.isEmpty()) {
        return;
    }
    removeDevice(m_selectedId);
}

QJsonObject DevicesGrid::toJson() const {
    QJsonObject object;
    QJsonArray devices;
    for (const Device& device : m_devices) {
        devices.append(deviceToJson(device));
    }
    object["devices"] = devices;
    return object;
}

void DevicesGrid::fromJson(const QJsonObject& object) {
    // Bulk load through apply*(), bypassing the undo stack.
    while (!m_devices.isEmpty()) {
        applyRemoveDeviceById(m_devices.first().id);
    }

    const QJsonArray devices = object.value("devices").toArray();
    for (const QJsonValue& value : devices) {
        bool ok = false;
        Device device = deviceFromJson(value.toObject(), &ok);
        if (!ok) {
            continue;
        }
        applyInsertDevice(device, m_devices.size());
    }
}

}  // namespace traceview
