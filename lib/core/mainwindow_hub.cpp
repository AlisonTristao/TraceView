// MainWindow, hub.peers watches and hub children's presence.
// One of the mainwindow*.cpp files, split by area; see lib/core/CLAUDE.md.

#include "mainwindow.h"

#include <QDateTime>
#include <algorithm>

#if defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

#include "backend/backend.h"
#ifdef TRACEVIEW_ENABLE_BLE
#include "bletransport.h"
#endif
#include "dashboard/dashboardgrid.h"
#include "dashboard/topicsampledispatcher.h"
#include "deviceconnection.h"
#include "devices/devicesgrid.h"
#include "diagnostics/framelog.h"
#include "diagnostics/notificationlog.h"
#include "ota/otadevicepanel.h"
#include "protocol/btpbackend.h"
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

#include "mainwindow_p.h"

namespace traceview {

using namespace mainwindow_detail;

void MainWindow::releaseHubPeerWatch(const QString& deviceId) {
    const auto it = m_hubPeerWatches.constFind(deviceId);
    if (it == m_hubPeerWatches.constEnd()) {
        return;
    }
    // Drop the SUBSCRIBE only if the connection is still around: on the
    // device-removed path it has already been taken out of the hash, and the
    // subscription died with its session anyway.
    if (it->handle != 0) {
        if (DeviceConnection* connection = m_deviceConnections.value(deviceId)) {
            connection->backend()->removeSubscriber(it->handle);
        }
    }
    m_hubPeerWatches.remove(deviceId);
}

bool MainWindow::ensureHubPeerWatch(const QString& parentDeviceId) {
    if (parentDeviceId.isEmpty()) {
        return false;
    }
    DeviceConnection* connection = m_deviceConnections.value(parentDeviceId);
    if (connection == nullptr) {
        return false;
    }

    HubPeersWatch& watch = m_hubPeerWatches[parentDeviceId];
    if (watch.handle != 0) {
        return true;  // already subscribed (survives a session drop -- see
                      // SubscriptionManager::onSessionLost)
    }

    // Resolution is retried on every call until it succeeds, because the
    // catalog it needs only exists once the manifest exchange has completed.
    // Scanned rather than looked up: DevicesGrid exposes no by-id accessor and
    // the list is a handful of entries.
    quint32 selfSourceId = 0;
    const QVector<Device> devices = m_devicesGrid->devices();
    for (const Device& device : devices) {
        if (device.id == parentDeviceId) {
            selfSourceId = deviceSelfSourceId(device);
            break;
        }
    }
    const QVector<CatalogTopicInfo> topics = connection->backend()->catalogTopics();
    for (const CatalogTopicInfo& topic : topics) {
        // Filtered by the hub's own source_id: a hub's session carries its
        // children's frames too, so its catalog is not guaranteed to describe
        // only itself. A robot behind the hub that happened to publish a topic
        // also called "hub.peers" must not be mistaken for the dongle's.
        if (topic.name != QLatin1String(kHubPeersTopicName) ||
            (selfSourceId != 0 && topic.sourceId != selfSourceId)) {
            continue;
        }

        QHash<quint16, QString> fieldIdToName;
        for (const CatalogTopicField& field : topic.fields) {
            fieldIdToName.insert(field.fieldId, field.name);
        }
        if (!watch.accumulator.resolve(fieldIdToName)) {
            // A topic named hub.peers whose schema is missing one of the six
            // arrays is not one this can decode. Left unsubscribed rather than
            // half-read: a peer row with no source_id is exactly what must
            // never reach Device::peerSourceId.
            continue;
        }

        watch.sourceId = topic.sourceId;
        watch.topicId = topic.topicId;
        watch.handle = connection->backend()->updateSubscriber(0, topic.sourceId, topic.topicId,
                                                               kHubPeersRequestedRateMillihz);
        break;
    }
    return watch.handle != 0;
}

QVector<HubPeer> MainWindow::hubPeersFor(const QString& parentDeviceId) {
    if (parentDeviceId.isEmpty()) {
        QVector<HubPeer> peers;
        for (const Device& candidate : m_devicesGrid->devices()) {
            DeviceConnection* connection = m_deviceConnections.value(candidate.id);
            if (!candidate.id.isEmpty() && connection && connection->isConnected() &&
                effectiveDevice(candidate).transportType != TransportType::HubChannel) {
                peers += hubPeersFor(candidate.id);
            }
        }
        return peers;
    }
    if (!ensureHubPeerWatch(parentDeviceId)) {
        return {};  // "Via:" not chosen, not connected, or manifest not in yet
    }
    // A robot the hub started hearing after its session's one enumeration
    // has no name here yet: ask the hub for that robot's manifest (answered
    // from the dongle's own cache) and label it on a later poll.
    constexpr qint64 kNameRequestCooldownMs = 5000;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const QHash<quint32, QString> names = m_hubPeerNames.value(parentDeviceId);
    auto* btp = qobject_cast<BtpBackend*>(m_deviceConnections.value(parentDeviceId)->backend());
    QVector<HubPeer> peers = m_hubPeerWatches[parentDeviceId].accumulator.peers();
    for (HubPeer& peer : peers) {
        peer.name = names.value(peer.sourceId);
        if (!peer.name.isEmpty() || btp == nullptr) {
            continue;
        }
        const QString key = parentDeviceId + QLatin1Char('/') + QString::number(peer.sourceId);
        if (nowMs - m_hubPeerNameRequestMs.value(key, 0) >= kNameRequestCooldownMs) {
            m_hubPeerNameRequestMs.insert(key, nowMs);
            btp->requestSourceCatalog(peer.sourceId);
        }
    }
    return peers;
}

void MainWindow::syncHubPeerWatches() {
    const QVector<Device> devices = m_devicesGrid->devices();
    for (const Device& stored : devices) {
        const Device device = withLastResolvedTarget(effectiveDevice(stored));
        if (device.transportType == TransportType::HubChannel && device.connected &&
            !device.parentDeviceId.isEmpty()) {
            ensureHubPeerWatch(device.parentDeviceId);
        }
    }
}

void MainWindow::reconcileHubChildPresence() {
    // A hub child's robot is "live" when its own frames are still reaching this
    // TraceView -- a channel-B frame that passed AEAD open, no older than this.
    // The dongle publishes authenticated peer presence at up to 2 Hz and
    // declares a missing robot offline after 1.5 s. Keep direct robot frames
    // as the stronger signal, but only for a short grace period so a powered
    // off robot is visible to the operator promptly.
    constexpr qint64 kPeerFrameLiveMs = 2500;
    // hub.peers is already a debounced/authenticated signal; adding another
    // five one-second UI ticks hid a confirmed disconnection for far too long.
    constexpr int kOfflineTicksToConfirm = 1;

    syncHubPeerWatches();

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    bool anyChanged = false;
    const QVector<Device> devices = m_devicesGrid->devices();
    for (const Device& stored : devices) {
        const Device device = withLastResolvedTarget(effectiveDevice(stored));
        if (device.transportType != TransportType::HubChannel || !device.connected ||
            device.parentDeviceId.isEmpty() || device.peerSourceId == 0) {
            continue;
        }

        // (1) Ground truth: are the robot's own frames reaching us end to end?
        // This is verified locally (AEAD open on channel B) and is exactly what
        // the operator sees in the BTP traffic monitor. It does NOT depend on
        // the dongle's hub.peers view, which tracks authenticated channel-C
        // STATUS separately and can lag or disagree -- the false-red this whole
        // rewrite is about.
        qint64 lastPeerFrameMs = 0;
        if (DeviceConnection* c = m_deviceConnections.value(device.id)) {
            if (auto* btp = qobject_cast<BtpBackend*>(c->backend())) {
                lastPeerFrameMs = btp->lastPeerDataFrameMsSinceEpoch();
            }
        }
        const bool dataFlowing = lastPeerFrameMs != 0 && nowMs - lastPeerFrameMs < kPeerFrameLiveMs;

        // (2) Fallback: the dongle's hub.peers opinion, for the window before a
        // subscription is producing telemetry. Also the only source of the
        // robot's boot_id, which onPeerPresence() needs for reboot detection.
        bool hubKnown = false;
        bool hubOnline = false;
        quint32 bootId = device.peerBootId;
        qint8 rssi = device.peerRssi;
        quint32 rttMs = device.peerRttMs;
        const auto watchIt = m_hubPeerWatches.constFind(device.parentDeviceId);
        if (watchIt != m_hubPeerWatches.constEnd() && watchIt->handle != 0) {
            const QVector<HubPeer> peers = watchIt->accumulator.peers();
            if (!peers.isEmpty()) {
                hubKnown = true;
                for (const HubPeer& peer : peers) {
                    if (peer.sourceId == device.peerSourceId) {
                        hubOnline = peer.online;
                        bootId = peer.bootId;
                        rssi = peer.rssi;
                        rttMs = peer.rttMs;
                        break;
                    }
                }
            }
        }

        // Combine the two positive signals (either means online), debounced on
        // the way down, sticky on `known`. Never a hard offline here: for a hub
        // child "connected" already means the dongle is relaying, so red is
        // reserved for the dongle link itself dropping (!device.connected).
        const HubChildPresence prev{device.peerOnline, device.peerPresenceKnown,
                                    m_hubChildOfflineTicks.value(device.id, 0)};
        const HubChildPresence v =
            hubChildPresence(dataFlowing, hubKnown, hubOnline, prev, kOfflineTicksToConfirm);
        m_hubChildOfflineTicks[device.id] = v.offlineTicks;
        const bool online = v.online;
        const bool known = v.known;

        if (online == device.peerOnline && known == device.peerPresenceKnown &&
            bootId == device.peerBootId && rssi == device.peerRssi && rttMs == device.peerRttMs) {
            continue;
        }
        // Announce only a genuine transition between two KNOWN states -- not the
        // first acquisition, and not "locating -> offline" (nothing was lost).
        if (known && device.peerPresenceKnown && online != device.peerOnline) {
            const QString name = device.name.isEmpty() ? tr("(unnamed)") : device.name;
            postStatus(online ? tr("%1: robot is responding again").arg(name)
                              : tr("%1: robot stopped responding (hub link still up)").arg(name),
                       5000, online ? StatusSeverity::Success : StatusSeverity::Warning, name);
        }
        m_devicesGrid->setDevicePeerState(device.id, online, known, bootId, rssi, rttMs);
        // The dashboard cells' own dot only knows connected/not -- give a hub
        // child's charts a live dot only while the robot's data is really
        // arriving, not merely while the cable to the dongle is in.
        m_dashboardGrid->setDeviceConnected(device.id, online);
        if (DeviceConnection* c = m_deviceConnections.value(device.id)) {
            c->backend()->onPeerPresence(online, bootId);
        }
        anyChanged = true;
    }
    if (anyChanged) {
        refreshDeviceStatusLabel();
    }
}

void MainWindow::onHubPeerFieldSample(const QString& deviceId, const TelemetryFieldBinding& binding,
                                      quint64 /*timestampUs*/, double value) {
    // Every device's Backend feeds this, so the first job is to drop the
    // overwhelming majority of samples: anything from a device with no
    // hub.peers watch, and anything from another topic on a device that has
    // one. That is a hash lookup per sample on devices that never become a
    // hub, which is why hooking this unconditionally in
    // createDeviceConnection() is affordable.
    const auto watchIt = m_hubPeerWatches.find(deviceId);
    if (watchIt == m_hubPeerWatches.end() || watchIt->handle == 0 ||
        binding.sourceId != watchIt->sourceId || binding.topicId != watchIt->topicId) {
        return;
    }
    watchIt->accumulator.append(binding.fieldId, binding.elementIndex, value);
}

}  // namespace traceview
