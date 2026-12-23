#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QtGlobal>
#include <optional>

#include "devices/device.h"

class QTimer;

namespace traceview {

class Backend;
class SerialTransport;
class UsbHidManager;
class HubTransport;
class TcpTransport;
#ifdef TRACEVIEW_ENABLE_BLE
class BleTransport;
#endif
class Transport;

enum class ConnectionPhase {
    Disconnected,
    Connecting,
    PreparingTransport,
    NegotiatingBtp,
    Ready,
};

// One device's connection: a Transport (raw bytes, picked by
// `transportType`) plus a Backend (the protocol, picked by `commType`; only
// BtpBackend exists). The transport type also picks BtpSession's framing
// and profile.
//
// connectTo*() records the intent to be online; a timer retries open()
// while intent and transport disagree (first connect and unplug/replug
// alike). Only disconnectFrom() or an empty target clears the intent, never
// a drop. The retry timer also reconciles m_reportedConnected (what
// connectionStateChanged told the app) with the transport, so a dropped or
// raced transition never leaves a device painted with the wrong state.
class DeviceConnection : public QObject {
    Q_OBJECT

    // Allows the transport regression fixture to simulate a physical hub link.
    friend class TestHubTransport;

public:
    explicit DeviceConnection(CommType commType,
                              TransportType transportType = TransportType::Serial,
                              QObject* parent = nullptr);
    ~DeviceConnection() override;

    // Whether this build can use `type` at all: a project may hold links made
    // on a computer with more ports than this phone. A connection of an
    // unsupported type can be created and told to connect; it only reports
    // errorOccurred() and stays disconnected.
    static bool supportsTransport(TransportType type);
    // Makes one type behave as not built in, for connections created after.
    static void setUnsupportedForTesting(std::optional<TransportType> type);

    // Delay before the next attempt after `failures` in a row: the retry tick
    // for the first kFastReconnectAttempts (a reboot comes back in seconds),
    // then doubling up to kMaxReconnectBackoffMs, so a device left off
    // overnight costs a few attempts an hour.
    static constexpr int kFastReconnectAttempts = 5;
    static constexpr int kMaxReconnectBackoffMs = 60000;
    static int reconnectBackoffMs(int failedAttempts, int tickMs);

    // Non-null only when transportType == TransportType::Serial; nullptr
    // otherwise. Concretely a SerialManager on desktop or an
    // AndroidUsbSerialTransport on Android (see core/serialtransport.h).
    // Callers that need serial-only extras (lineTerminator()) must check for
    // null first -- see
    // SerialWidgetBridge::wireWidget() for the pattern.
    SerialTransport* serialTransport() const {
        return m_serialTransport;
    }
    // Non-null only when transportType == TransportType::UsbHid; nullptr
    // otherwise.
    UsbHidManager* usbHidManager() const {
        return m_usbHidManager;
    }
    Backend* backend() const {
        return m_backend;
    }

    TransportType transportType() const {
        return m_transportType;
    }

    bool isConnected() const;
    ConnectionPhase connectionPhase() const {
        return m_connectionPhase;
    }
    // Current intent: true from connectTo() (with a non-empty target) until
    // disconnectFrom() or a connectTo() with an empty target -- stays true
    // across a transport drop/retry, unlike isConnected(). What the
    // status-dot click toggle (DeviceCard::connectToggleRequested) reads to
    // decide whether to connect or disconnect.
    bool wantsConnection() const {
        return m_shouldBeConnected;
    }
    // True from disconnectFrom() until the next connectTo*(). Tells a device
    // somebody switched off from one that is only waiting for a target (a hub
    // child whose parent does not exist yet): both have wantsConnection()
    // false, but only the second may be dialed without being asked.
    bool switchedOff() const {
        return m_switchedOff;
    }
    // While true, the retry timer's ticks do nothing -- set while this
    // device's config dialog is open, so it stops redialing with settings
    // the user is in the middle of changing. An explicit connect (dialog
    // OK/Connect -> MainWindow::onDeviceUpdated) clears it first.
    bool reconnectPaused() const {
        return m_reconnectPaused;
    }
    void setReconnectPaused(bool paused) {
        m_reconnectPaused = paused;
    }
    bool isAvailable() const {
        return m_transportAvailable;
    }

    // Serial (port name) or UsbHid (hidapi path; `baudRate` ignored): sets
    // the target and the intent to be online. An empty target means not
    // configured: clears the intent and closes. A changed target or baud
    // reconnects at once.
    void connectTo(const QString& target, qint32 baudRate);
    // HubChannel only: the target is the parent connection plus the robot's
    // source_id. A null parent or zero peer means not configured.
    // `selfSourceId` is the child's own stable id (hubChannelSourceId()), by
    // which the hub routes replies; `endpointKey` is deriveChannelKey() of
    // Device::peerPassword. Without a key every sealed send/receive is
    // refused, never sent in the clear.
    void connectVia(DeviceConnection* parentConnection, quint32 selfSourceId, quint32 peerSourceId,
                    const QByteArray& endpointKey);
    // TCP only. An empty host or zero port means not configured.
    // `endpointKey` as for connectVia(); without one, sealed replies are
    // dropped but the link still comes up for unsealed traffic.
    // `fallbackHost` is dialed when mDNS does not answer for a *.local host.
    void connectToTcp(const QString& host, quint16 port, const QByteArray& endpointKey,
                      const QString& fallbackHost = QString());
    // BLE only. `address` is a
    // discovery hint, not identity (Device::bleAddress); empty means not
    // configured. `endpointKey` as for connectToTcp().
    void connectToBle(const QString& address, const QByteArray& endpointKey);
    // Marks intent "offline" and closes. Stops the retry timer -- unlike a
    // transport drop, this does not come back on its own.
    void disconnectFrom();

    // Tries again from the event loop instead of at the next retry tick, for a
    // link that just dropped. Asynchronous so it can be called from inside
    // connectionStateChanged. Does nothing with auto-reconnect off, and
    // otherwise obeys the same conditions (intent, pause, backoff) as a tick.
    void retrySoon();
    // Tries again at once, backoff forgotten: something just made a retry
    // worth it (a cable plugged back in).
    void retryNow();

    // Platform/lifecycle boundary. Availability does not erase the user's
    // connection intent: suspension closes the current session and pauses
    // retries; making the environment available starts a fresh session.
    void setAvailable(bool available);
    void suspend() {
        setAvailable(false);
    }
    void resume() {
        setAvailable(true);
    }

    // No-op unless transportType == TransportType::Serial -- USB HID has no
    // console/raw-text channel for a line terminator to apply to (see
    // Device::lineTerminator's own comment).
    void setLineTerminator(int terminator);

signals:
    // Mirrors Transport::connectionStateChanged so callers don't have to
    // reach through serialTransport()/usbHidManager() themselves.
    void connectionStateChanged(bool connected);
    // Rich asynchronous phase for UI/platform consumers. The boolean signal
    // above remains for existing dashboard consumers.
    void connectionPhaseChanged(traceview::ConnectionPhase phase);

    void availabilityChanged(bool available);
    // Mirrors Backend::deviceIdentified so callers don't have to reach
    // through backend() themselves.
    void deviceIdentified(const QString& btpVersion, const QString& btpId);
    // Mirrors Backend::keyRejected.
    void keyRejected(bool rejected);
    // Mirrors TcpTransport::recoveryChanged (TCP only): the address where
    // TraceKit's recovery firmware answered, empty when not seen.
    void recoveryChanged(const QString& address);
    // Mirrors TcpTransport::hostResolved: the address mDNS gave for the host.
    void tcpHostResolved(const QString& host, const QString& address);
    // Mirrors Backend::deviceInfoReported (the device's MANIFEST_DATA
    // source_info block, BTP's docs/commands.md section 3.12).
    void deviceInfoReported(const QVector<traceview::DeviceInfoRecord>& info);
    // Transport::errorOccurred passed on (e.g. a Linux PermissionError for a
    // user outside dialout), so a failed connect is visible.
    void errorOccurred(const QString& message);

private:
    void setConnectionPhase(ConnectionPhase phase);
    // The single place connectionStateChanged is emitted from: deduplicated
    // against m_reportedConnected, and moves the phase along with it
    // (connected -> NegotiatingBtp, or Ready for a hub child; disconnected ->
    // Disconnected).
    void reportConnected(bool connected);
    // A hub child has no attempt of its own -- its state is a pure function
    // of its parent's (HubTransport::isConnected()) and the intent. Brings
    // the reported state and phase in line with that, idempotently.
    void syncHubState();
    void attemptReconnect();
    // True, having recorded the intent and reported why, when this
    // connection's transport is not in this build.
    bool refuseUnsupported(bool wanted);
    // Intentional close path, also of an attempt that has not come up yet.
    // Unlike session-recovery recycling, this first asks an established serial
    // BTP session to close and drains that final frame before lowering DTR/RTS.
    void closeTransportGracefully();

    TransportType m_transportType;
    const bool m_supported;
    Transport* m_transport = nullptr;
    SerialTransport* m_serialTransport = nullptr;
    UsbHidManager* m_usbHidManager = nullptr;
    HubTransport* m_hubTransport = nullptr;
    TcpTransport* m_tcpTransport = nullptr;
#ifdef TRACEVIEW_ENABLE_BLE
    BleTransport* m_bleTransport = nullptr;
#endif
    Backend* m_backend = nullptr;
    QTimer* m_retryTimer;
    // TCP only: the device answered as TraceKit's recovery. No BTP dial is
    // made meanwhile (its port is closed in recovery); m_recoveryPoll asks
    // /status instead, and the moment recovery is gone the backoff is reset
    // and the device dialed at once. See onRecoveryChanged().
    bool m_inRecovery = false;
    QTimer* m_recoveryPoll = nullptr;
    void onRecoveryChanged(const QString& address);
    // What is known about recovery belongs to one target and one intent: a
    // new target, a Disconnect or a Connect after one starts from "not seen".
    void forgetRecovery();
    QString m_target;
    qint32 m_baudRate = 0;
    QString m_tcpHost;
    quint16 m_tcpPort = 0;
    QString m_bleAddress;
    bool m_shouldBeConnected = false;
    bool m_switchedOff = false;
    bool m_reconnectPaused = false;
    bool m_transportAvailable = true;
    bool m_attemptInProgress = false;
    quint64 m_attemptSerial = 0;
    // The backend identified the device since the transport last changed
    // state. Kept apart from the phase, which misses it when the link was
    // reported up late (see attemptReconnect()'s reconciliation).
    bool m_sessionUp = false;
    // Last value emitted through connectionStateChanged -- see
    // reportConnected().
    bool m_reportedConnected = false;
    // What connectVia() last configured, so a repeat call with the same
    // arguments (MainWindow::reattachHubChildren() runs on every device
    // update, including every live connected/identity change) is a no-op
    // instead of knocking an established child back to Connecting.
    QPointer<DeviceConnection> m_hubParent;
    quint32 m_hubSelfSourceId = 0;
    QByteArray m_hubEndpointKey;
    ConnectionPhase m_connectionPhase = ConnectionPhase::Disconnected;
    // Attempts started since the last session (since the link was last up, for
    // a cable; or since a new target /
    // an explicit connect), and the monotonic time before which the retry
    // tick skips starting another -- see reconnectBackoffMs().
    void resetReconnectBackoff();
    int m_attemptsSinceUp = 0;
    qint64 m_nextAttemptMs = 0;
    QElapsedTimer m_backoffClock;
};

}  // namespace traceview
