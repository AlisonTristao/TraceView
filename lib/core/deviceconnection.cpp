#include "deviceconnection.h"

#include <QTimer>
#include <btp/codec.hpp>

#include "backend/backend.h"
#include "core/applog.h"
#include "hubtransport.h"
#include "preferences/appsettings.h"
#include "protocol/btpbackend.h"
#include "tcptransport.h"
#ifdef TRACEVIEW_ENABLE_SERIAL
#ifdef Q_OS_ANDROID
#include "androidusbserialtransport.h"
#else
#include "serialmanager.h"
#endif
#endif
#ifdef TRACEVIEW_ENABLE_USB_HID
#include "usbhidmanager.h"
#endif
#ifdef TRACEVIEW_ENABLE_BLE
#include "bletransport.h"
#endif

namespace traceview {

namespace {
// How often a device with an unmet "should be online" intent retries
// open() -- covers both a freshly configured device's first attempt and
// recovering from an unplug/replug without any user action.
constexpr int kCloseWriteDrainTimeoutMs = 250;

// BtpBackend/BtpSession speak two independent axes -- link framing and
// encode profile (btp::TransportLimits, the BTP library's own type; see
// btpsession.h for why they are separate); Device speaks TransportType
// (devices/device.h, dependency-free of btp::codec). This is the one place
// that needs to know both -- traceview_devices still doesn't depend on
// btp::codec.
struct BtpSessionAxes {
    BtpSession::Framing framing;
    btp::TransportLimits encodeProfile;
};

// Written out per transport, not derived from the profile: HubChannel
// encodes under ESP-NOW though its link is a cable, because its frames end
// up in radio datagrams and the hub relays them without re-fragmenting.
// It is PreFramed because the parent hands over one unwrapped frame at a time.
BtpSessionAxes toBtpSessionAxes(TransportType type) {
    switch (type) {
        case TransportType::Serial:
            return {BtpSession::Framing::CobsStream, btp::kSerialTransport};
        case TransportType::UsbHid:
            return {BtpSession::Framing::PreFramed, btp::kUsbHidTransport};
        case TransportType::HubChannel:
            return {BtpSession::Framing::PreFramed, btp::kEspNowTransport};
        case TransportType::Tcp:
            // Sends under the Serial profile, not btp::kTcpTransport: the
            // robot's stream decoder (bally_OS StreamFraming) stops at 4096
            // octets. Receiving still takes the robot's 8192-octet TCP frames
            // (btpReceiveLimits()).
            return {BtpSession::Framing::CobsStream, btp::kSerialTransport};
        case TransportType::Ble:
            // COBS on BLE too (fragmentation-and-transports.md section 8):
            // neither transport bounds a frame. Serial profile, as for TCP;
            // the robot's own BLE frames (512) are well inside it.
            return {BtpSession::Framing::CobsStream, btp::kSerialTransport};
    }
    return {BtpSession::Framing::CobsStream, btp::kSerialTransport};
}
// Stands in for a transport this build does not have (USB on iOS, HID on
// Android), so a device saved on another computer is merely never connected.
class UnavailableTransport : public Transport {
public:
    using Transport::Transport;
    void close() override {}
    bool isConnected() const override {
        return false;
    }
    bool write(const QByteArray&) override {
        return false;
    }
};

std::optional<TransportType> g_unsupportedForTesting;

}  // namespace

bool DeviceConnection::supportsTransport(TransportType type) {
    if (g_unsupportedForTesting == type) {
        return false;
    }
    switch (type) {
        case TransportType::Serial:
#ifdef TRACEVIEW_ENABLE_SERIAL
            return true;
#else
            return false;
#endif
        case TransportType::UsbHid:
#ifdef TRACEVIEW_ENABLE_USB_HID
            return true;
#else
            return false;
#endif
        case TransportType::Ble:
#ifdef TRACEVIEW_ENABLE_BLE
            return true;
#else
            return false;
#endif
        case TransportType::HubChannel:
        case TransportType::Tcp:
            break;
    }
    return true;
}

void DeviceConnection::setUnsupportedForTesting(std::optional<TransportType> type) {
    g_unsupportedForTesting = type;
}

bool DeviceConnection::refuseUnsupported(bool wanted) {
    if (m_supported) {
        return false;
    }
    m_shouldBeConnected = wanted;
    m_switchedOff = false;
    if (wanted) {
        emit errorOccurred(tr("This version of TraceView has no support for this kind of connection"));
    }
    return true;
}

DeviceConnection::DeviceConnection(CommType commType, TransportType transportType, QObject* parent)
    : QObject(parent),
      m_transportType(transportType),
      m_supported(supportsTransport(transportType)) {
    if (!m_supported) {
        m_transport = new UnavailableTransport(this);
    } else switch (transportType) {
        case TransportType::Serial:
#ifdef TRACEVIEW_ENABLE_SERIAL
#ifdef Q_OS_ANDROID
        {
            auto* usbSerial = new AndroidUsbSerialTransport(this);
            // A replug is the moment a retry can succeed -- take it now
            // rather than after the wait earlier failures built up. A no-op
            // while connected or mid-attempt.
            connect(usbSerial, &AndroidUsbSerialTransport::deviceAttached, this,
                    &DeviceConnection::retryNow);
            m_serialTransport = usbSerial;
        }
#else
            m_serialTransport = new SerialManager(this);
#endif
            m_transport = m_serialTransport;
            break;
#else
            break;  // not in this build: m_supported is false
#endif
        case TransportType::UsbHid:
#ifdef TRACEVIEW_ENABLE_USB_HID
            m_usbHidManager = new UsbHidManager(this);
            m_transport = m_usbHidManager;
            break;
#else
            break;  // not in this build: m_supported is false
#endif
        case TransportType::HubChannel:
            // Built unconfigured (peer 0) and pointed at a robot later by
            // connectVia(), the same way the other two are built before
            // anyone knows which port or path they will open.
            m_hubTransport = new HubTransport(0, this);
            m_transport = m_hubTransport;
            break;
        case TransportType::Tcp:
            m_tcpTransport = new TcpTransport(this);
            // m_retryTimer retries every transport. TcpTransport's own
            // reconnect would race it, and its connect would skip
            // PreparingTransport and be dropped by the phase gate below.
            m_tcpTransport->setReconnectEnabled(false);
            connect(m_tcpTransport, &TcpTransport::recoveryChanged, this,
                    &DeviceConnection::onRecoveryChanged);
            m_recoveryPoll = new QTimer(this);
            m_recoveryPoll->setInterval(3000);
            connect(m_recoveryPoll, &QTimer::timeout, this, [this]() {
                if (!m_shouldBeConnected) {
                    m_recoveryPoll->stop();  // disconnected on purpose: stop asking
                    return;
                }
                m_tcpTransport->probeRecovery();
            });
            connect(m_tcpTransport, &TcpTransport::hostResolved, this,
                    &DeviceConnection::tcpHostResolved);
            m_transport = m_tcpTransport;
            break;
        case TransportType::Ble:
#ifdef TRACEVIEW_ENABLE_BLE
            // Unlike TcpTransport, BleTransport has no internal reconnect
            // of its own to disable -- see its class comment: every attempt
            // is a clean rebuild, driven solely by DeviceConnection's own
            // m_retryTimer/attemptReconnect(), uniformly across transports.
            m_bleTransport = new BleTransport(this);
            m_transport = m_bleTransport;
            break;
#else
            break;  // not in this build: m_supported is false
#endif
    }

    switch (commType) {
        case CommType::Btp: {
            const BtpSessionAxes axes = toBtpSessionAxes(transportType);
            const auto sessionStartMode =
                (transportType == TransportType::Tcp || transportType == TransportType::Ble)
                    ? BtpBackend::SessionStartMode::DirectBtp
                    : BtpBackend::SessionStartMode::Console;
            m_backend = new BtpBackend(axes.framing, axes.encodeProfile, sessionStartMode, this);
            break;
        }
    }

    // Against the Transport base, the same for every transport.
    connect(m_transport, &Transport::dataReceived, m_backend, &Backend::feedBytes);
    connect(m_backend, &Backend::bytesToWrite, this, [this](const QByteArray& data) {
        if (!m_transport->write(data)) {
            const QString reason = tr("transport rejected %1 bytes").arg(data.size());
            m_backend->onTransportWriteRejected(reason);
        }
    });
    connect(m_transport, &Transport::connectionStateChanged, m_backend,
            &Backend::onTransportConnectionChanged);
    connect(m_transport, &Transport::connectionStateChanged, this, [this](bool connected) {
        m_sessionUp = false;  // the backend starts a new session with the link
        if (m_transportType == TransportType::HubChannel) {
            // A hub child makes no attempts of its own, so there is no
            // attempt for a stale signal to belong to: the phase gate below
            // does not apply. Gating it anyway is what left children red --
            // connectVia() sets Connecting and then attaches, and a parent
            // that is already up reports connected right there, in the one
            // phase the gate throws a `true` away in.
            syncHubState();
            return;
        }
        if (connected &&
            (!m_shouldBeConnected || m_connectionPhase != ConnectionPhase::PreparingTransport)) {
            // Not ours to act on now; attemptReconnect() reconciles it on the
            // next tick if the link really is up and wanted.
            return;
        }
        if (!connected && m_shouldBeConnected &&
            (m_connectionPhase == ConnectionPhase::Connecting ||
             m_connectionPhase == ConnectionPhase::PreparingTransport)) {
            // A late close from a superseded attempt must not tear down the
            // phase of the new attempt -- but the link it reported on is
            // gone, so the app must still stop showing it as connected.
            m_attemptInProgress = false;
            if (m_reportedConnected) {
                m_reportedConnected = false;
                emit connectionStateChanged(false);
            }
            return;
        }
        m_attemptInProgress = false;
        reportConnected(connected);
    });
    connect(m_transport, &Transport::errorOccurred, this, &DeviceConnection::errorOccurred);
    connect(m_backend, &Backend::deviceIdentified, this, &DeviceConnection::deviceIdentified);
    connect(m_backend, &Backend::keyRejected, this, &DeviceConnection::keyRejected);
    connect(m_backend, &Backend::deviceIdentified, this, [this](const QString&, const QString&) {
        m_sessionUp = true;
        if (m_shouldBeConnected && m_connectionPhase == ConnectionPhase::NegotiatingBtp) {
            setConnectionPhase(ConnectionPhase::Ready);
        }
    });
    connect(m_backend, &Backend::deviceInfoReported, this, &DeviceConnection::deviceInfoReported);
    connect(m_transport, &Transport::errorOccurred, this, [this](const QString&) {
        if (!m_transport->isConnected() &&
            (m_connectionPhase == ConnectionPhase::PreparingTransport ||
             m_connectionPhase == ConnectionPhase::NegotiatingBtp ||
             m_connectionPhase == ConnectionPhase::Ready)) {
            m_attemptInProgress = false;
            reportConnected(false);
        }
    });
    // A dead session on a live transport (failed handshake, or a dongle back
    // in console mode after Ready): close it so the retry timer reopens it
    // and the handshake restarts. Otherwise the device and its hub children
    // look connected and never talk. With auto-reconnect off too: it decides
    // whether to dial again, not whether a dead link may look alive. Never for
    // a hub child, whose parent is fine.
    connect(m_backend, &Backend::sessionRecoveryNeeded, this, [this] {
        if (m_transportType != TransportType::HubChannel && m_shouldBeConnected &&
            (m_connectionPhase == ConnectionPhase::NegotiatingBtp ||
             m_connectionPhase == ConnectionPhase::Ready)) {
            qCInfo(lcConnection) << "session lost on a live transport, recycling" << m_target;
            m_transport->close();
        }
    });

    m_backoffClock.start();
    m_retryTimer = new QTimer(this);
    m_retryTimer->setInterval(AppSettings::instance().reconnectIntervalSeconds() * 1000);
    connect(m_retryTimer, &QTimer::timeout, this, &DeviceConnection::attemptReconnect);
    connect(&AppSettings::instance(), &AppSettings::connectionPreferencesChanged, this, [this] {
        m_retryTimer->setInterval(AppSettings::instance().reconnectIntervalSeconds() * 1000);
        if (!AppSettings::instance().autoReconnect()) {
            m_retryTimer->stop();
        } else if (m_shouldBeConnected) {
            // Also while connected: the tick is what reconciles the reported
            // state (see attemptReconnect()).
            m_retryTimer->start();
        }
    });
}

DeviceConnection::~DeviceConnection() {
    m_shouldBeConnected = false;
    m_attemptInProgress = false;
    if (m_retryTimer) {
        m_retryTimer->stop();
    }
    closeTransportGracefully();
}

bool DeviceConnection::isConnected() const {
    return m_transport->isConnected();
}

void DeviceConnection::connectTo(const QString& target, qint32 baudRate) {
    if (refuseUnsupported(!target.isEmpty())) {
        return;
    }
    const bool targetChanged = target != m_target || baudRate != m_baudRate;
    // Same target, already wanted, already up or on its way up: nothing to
    // do. MainWindow calls this on every deviceUpdated, whatever was edited.
    // Falling through would knock the phase back to Connecting mid-handshake,
    // and in Connecting both the Ready promotion and a later drop are ignored.
    if (!targetChanged && !target.isEmpty() && m_shouldBeConnected && m_transportAvailable &&
        (m_transport->isConnected() || m_attemptInProgress)) {
        if (AppSettings::instance().autoReconnect() && !m_retryTimer->isActive()) {
            m_retryTimer->start();
        }
        return;
    }
    const bool wasWanted = m_shouldBeConnected;
    m_target = target;
    m_baudRate = baudRate;
    m_shouldBeConnected = !target.isEmpty();
    m_switchedOff = false;
    m_attemptInProgress = false;
    if (targetChanged || !wasWanted) {
        resetReconnectBackoff();
    }

    if (!m_shouldBeConnected) {
        qCInfo(lcConnection) << "target cleared, intent now offline";
        m_retryTimer->stop();
        closeTransportGracefully();
        reportConnected(false);
        return;
    }
    if (!m_transportAvailable) {
        setConnectionPhase(ConnectionPhase::Disconnected);
        return;
    }
    setConnectionPhase(ConnectionPhase::Connecting);
    qCInfo(lcConnection) << "target set to" << target << "baud" << baudRate
                        << (targetChanged ? "(changed)" : "(unchanged)");

    if (targetChanged) {
        closeTransportGracefully();
    }
    attemptReconnect();
    if (AppSettings::instance().autoReconnect()) {
        m_retryTimer->start();
    }
}

void DeviceConnection::connectToTcp(const QString& host, quint16 port,
                                    const QByteArray& endpointKey, const QString& fallbackHost) {
    if (m_tcpTransport == nullptr) {
        return;
    }
    m_tcpTransport->setFallbackHost(fallbackHost);

    const QString trimmedHost = host.trimmed();
    const bool targetChanged = trimmedHost != m_tcpHost || port != m_tcpPort;
    m_tcpHost = trimmedHost;
    m_tcpPort = port;
    const bool wasWanted = m_shouldBeConnected;
    m_shouldBeConnected = !trimmedHost.isEmpty() && port != 0;
    m_switchedOff = false;

    if (targetChanged || !wasWanted) {
        forgetRecovery();
    }

    // Before the link comes up: a sealed reply may arrive with the first
    // bytes. Not setHubEndpoint() (see BtpBackend::setDirectEndpointKey()).
    if (auto* btpBackend = qobject_cast<BtpBackend*>(m_backend)) {
        btpBackend->setDirectEndpointKey(endpointKey);
    }

    if (!m_shouldBeConnected) {
        qCInfo(lcConnection) << "TCP target cleared, intent now offline";
        m_retryTimer->stop();
        closeTransportGracefully();
        reportConnected(false);
        return;
    }
    // Same idempotency as connectTo() -- see its comment.
    if (!targetChanged && wasWanted && m_transportAvailable &&
        (m_transport->isConnected() || m_attemptInProgress)) {
        if (AppSettings::instance().autoReconnect() && !m_retryTimer->isActive()) {
            m_retryTimer->start();
        }
        return;
    }
    m_attemptInProgress = false;
    // Always, not only on a new target: this path is an explicit Connect or
    // an applied edit, and must dial now rather than wait out a backoff that
    // earlier failures (a reboot, a stay in recovery) built up.
    resetReconnectBackoff();
    if (!m_transportAvailable) {
        setConnectionPhase(ConnectionPhase::Disconnected);
        return;
    }
    setConnectionPhase(ConnectionPhase::Connecting);
    qCInfo(lcConnection) << "TCP target set to" << m_tcpHost << m_tcpPort
                        << (targetChanged ? "(changed)" : "(unchanged)");

    if (targetChanged) {
        closeTransportGracefully();
    }
    attemptReconnect();
    if (AppSettings::instance().autoReconnect()) {
        m_retryTimer->start();
    }
}

void DeviceConnection::connectToBle(const QString& address, const QByteArray& endpointKey) {
    if (refuseUnsupported(!address.trimmed().isEmpty())) {
        return;
    }
#ifdef TRACEVIEW_ENABLE_BLE
    if (m_bleTransport == nullptr) {
        return;
    }

    const QString trimmedAddress = address.trimmed();
    const bool targetChanged = trimmedAddress != m_bleAddress;
    m_bleAddress = trimmedAddress;
    const bool wasWanted = m_shouldBeConnected;
    m_shouldBeConnected = !trimmedAddress.isEmpty();
    m_switchedOff = false;

    // As in connectToTcp().
    if (auto* btpBackend = qobject_cast<BtpBackend*>(m_backend)) {
        btpBackend->setDirectEndpointKey(endpointKey);
    }

    if (!m_shouldBeConnected) {
        qCInfo(lcConnection) << "BLE target cleared, intent now offline";
        m_retryTimer->stop();
        closeTransportGracefully();
        reportConnected(false);
        return;
    }
    // Same idempotency as connectTo() -- see its comment.
    if (!targetChanged && wasWanted && m_transportAvailable &&
        (m_transport->isConnected() || m_attemptInProgress)) {
        if (AppSettings::instance().autoReconnect() && !m_retryTimer->isActive()) {
            m_retryTimer->start();
        }
        return;
    }
    m_attemptInProgress = false;
    if (targetChanged || !wasWanted) {
        resetReconnectBackoff();
    }
    if (!m_transportAvailable) {
        setConnectionPhase(ConnectionPhase::Disconnected);
        return;
    }
    setConnectionPhase(ConnectionPhase::Connecting);
    qCInfo(lcConnection) << "BLE target set to" << m_bleAddress
                        << (targetChanged ? "(changed)" : "(unchanged)");

    if (targetChanged) {
        closeTransportGracefully();
    }
    attemptReconnect();
    if (AppSettings::instance().autoReconnect()) {
        m_retryTimer->start();
    }
#else
    Q_UNUSED(address);
    Q_UNUSED(endpointKey);
#endif
}

void DeviceConnection::connectVia(DeviceConnection* parentConnection, quint32 selfSourceId,
                                  quint32 peerSourceId, const QByteArray& endpointKey) {
    if (m_hubTransport == nullptr) {
        return;
    }

    // Same ambient-intent model as connectTo(): "not configured" means no
    // parent or no peer, and anything else means this child should be online
    // whenever its parent is. A parent that drops does NOT clear the intent,
    // so the child comes back on its own when the cable does -- which is the
    // behavior a hub needs, since the parent going away is the common case
    // (unplugging the dongle) and not an instruction from the user.
    const bool wantConnection = parentConnection != nullptr && peerSourceId != 0;
    m_switchedOff = false;

    // MainWindow::reattachHubChildren() re-issues this for every child on
    // every device update -- including the parent's own connected/identity
    // changes, from inside the parent's signals. With nothing changed that
    // must be a no-op, not a reset of an established child.
    const bool unchanged = m_hubParent == parentConnection && m_hubSelfSourceId == selfSourceId &&
                           m_hubTransport->peerSourceId() == peerSourceId &&
                           m_hubEndpointKey == endpointKey &&
                           m_shouldBeConnected == wantConnection &&
                           m_hubTransport->isAttached() == wantConnection;
    if (unchanged) {
        syncHubState();
        return;
    }

    m_hubParent = parentConnection;
    m_hubSelfSourceId = selfSourceId;
    m_hubEndpointKey = endpointKey;
    // Set before attaching: attaching to a parent that is already up reports
    // connected synchronously, and that report is judged against the intent.
    m_shouldBeConnected = wantConnection;
    m_attemptInProgress = false;

    // Told before the link can come up, because coming up is what makes the
    // child ask its robot for a catalog -- and it has to know which robot by
    // then. It also fixes the child's own source_id, which BtpBackend latches
    // exactly once on its first connect: attaching first would let a parent
    // that is already up bring this backend up as a console session under a
    // random identity, for good.
    if (auto* btpBackend = qobject_cast<BtpBackend*>(m_backend)) {
        btpBackend->setHubEndpoint(selfSourceId, peerSourceId, endpointKey);
    }

    if (!wantConnection) {
        m_retryTimer->stop();
        m_hubTransport->setPeerSourceId(peerSourceId);
        closeTransportGracefully();
        reportConnected(false);
        return;
    }

    m_hubTransport->setPeerSourceId(peerSourceId);
    m_hubTransport->attachTo(parentConnection);
    syncHubState();
    if (AppSettings::instance().autoReconnect()) {
        m_retryTimer->start();
    }
}

void DeviceConnection::disconnectFrom() {
    qCInfo(lcConnection) << "disconnect requested for" << m_target;
    m_shouldBeConnected = false;
    m_switchedOff = true;
    m_attemptInProgress = false;
    m_retryTimer->stop();
    forgetRecovery();
    closeTransportGracefully();
    reportConnected(false);
}

void DeviceConnection::retrySoon() {
    if (AppSettings::instance().autoReconnect()) {
        QTimer::singleShot(0, this, &DeviceConnection::attemptReconnect);
    }
}

void DeviceConnection::retryNow() {
    resetReconnectBackoff();
    attemptReconnect();
}

void DeviceConnection::setAvailable(bool available) {
    if (m_transportAvailable == available) {
        return;
    }
    m_transportAvailable = available;
    emit availabilityChanged(available);
    m_attemptInProgress = false;

    if (!available) {
        m_retryTimer->stop();
        closeTransportGracefully();
        reportConnected(false);
        return;
    }

    if (!m_supported || !m_shouldBeConnected) {
        return;
    }
    if (!m_transport->isConnected()) {
        setConnectionPhase(ConnectionPhase::Connecting);
        resetReconnectBackoff();  // the port just (re)appeared: try it now
        attemptReconnect();
    }
    if (AppSettings::instance().autoReconnect()) {
        m_retryTimer->start();
    }
}

void DeviceConnection::setConnectionPhase(ConnectionPhase phase) {
    if (m_connectionPhase == phase) {
        return;
    }
    m_connectionPhase = phase;
    if (phase == ConnectionPhase::Ready) {
        resetReconnectBackoff();
    }
    emit connectionPhaseChanged(phase);
}

void DeviceConnection::reportConnected(bool connected) {
    if (connected && m_transportType != TransportType::Tcp &&
        m_transportType != TransportType::Ble) {
        // A cable, or a hub's: opening it again is cheap and local. Over the
        // network a link that opens proves little -- a peer that accepts and
        // never answers HELLO would be dialed forever at full pace -- so there
        // only a session counts (setConnectionPhase()).
        resetReconnectBackoff();
    }
    if (m_reportedConnected != connected) {
        m_reportedConnected = connected;
        emit connectionStateChanged(connected);
        // A listener may have changed our state re-entrantly (a disconnect
        // from the UI, say); its outcome wins over this one's phase.
        if (m_reportedConnected != connected) {
            return;
        }
    }
    if (!connected) {
        m_sessionUp = false;
        // A listener of the emit above may have started the next attempt
        // already (applyDeviceTarget() -> attemptReconnect()). Overwriting
        // its phase with Disconnected would orphan it: a failure would be
        // ignored and every later retry refused.
        if (m_attemptInProgress && m_connectionPhase == ConnectionPhase::PreparingTransport) {
            return;
        }
        setConnectionPhase(ConnectionPhase::Disconnected);
        return;
    }
    if (m_connectionPhase != ConnectionPhase::NegotiatingBtp &&
        m_connectionPhase != ConnectionPhase::Ready) {
        setConnectionPhase(m_transportType == TransportType::HubChannel || m_sessionUp
                               ? ConnectionPhase::Ready
                               : ConnectionPhase::NegotiatingBtp);
    }
}

void DeviceConnection::syncHubState() {
    if (m_hubTransport == nullptr) {
        return;
    }
    if (m_shouldBeConnected && m_transportAvailable && m_hubTransport->isConnected()) {
        reportConnected(true);
        return;
    }
    if (m_reportedConnected) {
        reportConnected(false);
    }
    // Waiting on the parent is Connecting, not Disconnected: the intent is
    // still on and nothing but the parent stands in the way.
    setConnectionPhase(m_shouldBeConnected && m_transportAvailable ? ConnectionPhase::Connecting
                                                                   : ConnectionPhase::Disconnected);
}

void DeviceConnection::closeTransportGracefully() {
    if (m_hubTransport != nullptr) {
        // Always, not only while connected: close() is also what detaches a
        // child from its parent, and a child left attached under an "offline"
        // intent would still be handed the parent's link coming up.
        m_hubTransport->close();
        return;
    }
    if (!m_transport->isConnected()) {
        // An attempt still under way: left alone, it would come up later on a
        // target, or under an intent, that no longer holds.
        m_transport->close();
        return;
    }

#ifdef TRACEVIEW_ENABLE_SERIAL
    if (m_serialTransport != nullptr) {
        if (auto* btpBackend = qobject_cast<BtpBackend*>(m_backend)) {
            if (btpBackend->requestSessionClose()) {
                // bytesToWrite -> SerialTransport::write is a direct connection
                // in this thread, so the frame is already queued here. Drain
                // it before close() lowers DTR and tears the native CDC down.
                m_serialTransport->drainWrites(kCloseWriteDrainTimeoutMs);
            }
        }
    }
#endif
    m_transport->close();
}

void DeviceConnection::setLineTerminator(int terminator) {
#ifdef TRACEVIEW_ENABLE_SERIAL
    if (m_serialTransport) {
        m_serialTransport->setLineTerminator(LineTerminator(terminator));
    }
#else
    Q_UNUSED(terminator);
#endif
}

int DeviceConnection::reconnectBackoffMs(int failedAttempts, int tickMs) {
    if (failedAttempts < kFastReconnectAttempts) {
        return 0;
    }
    const int doublings = qMin(failedAttempts - kFastReconnectAttempts + 1, 16);
    const qint64 wait = qint64(qMax(tickMs, 1)) << doublings;
    return int(qMin<qint64>(wait, kMaxReconnectBackoffMs));
}

void DeviceConnection::forgetRecovery() {
    if (m_tcpTransport == nullptr) {
        return;
    }
    // First, so the transport's report below is not read as "the device left
    // recovery", which dials it.
    m_inRecovery = false;
    m_recoveryPoll->stop();
    m_tcpTransport->forgetRecovery();
}

void DeviceConnection::onRecoveryChanged(const QString& address) {
    const bool inRecovery = !address.isEmpty();
    if (inRecovery != m_inRecovery) {
        m_inRecovery = inRecovery;
        if (inRecovery) {
            qCInfo(lcConnection) << "in recovery: polling" << address << "instead of dialing";
            m_recoveryPoll->start();
        } else {
            m_recoveryPoll->stop();
            if (m_shouldBeConnected && !m_transport->isConnected()) {
                // Out of recovery, most likely rebooting into the app: dial
                // now, not after the backoff the failed dials built up.
                qCInfo(lcConnection) << "left recovery: dialing now";
                resetReconnectBackoff();
                m_attemptInProgress = false;
                attemptReconnect();
            }
        }
    }
    emit recoveryChanged(address);
}

void DeviceConnection::resetReconnectBackoff() {
    m_attemptsSinceUp = 0;
    m_nextAttemptMs = 0;
}

void DeviceConnection::attemptReconnect() {
    if (!m_supported || !m_shouldBeConnected || !m_transportAvailable || m_reconnectPaused) {
        return;
    }
    if (m_hubTransport != nullptr) {
        // A hub child has no port to reopen: its link is its parent's, which
        // it already watches. What the tick does here is re-attach a child
        // that close() detached (suspend/resume) and reconcile.
        if (!m_hubTransport->isAttached() && m_hubParent != nullptr) {
            m_hubTransport->attachTo(m_hubParent);
        }
        syncHubState();
        return;
    }
    if (m_transport->isConnected()) {
        // The link is up; make sure the app has been told so. A `true` the
        // phase gate dropped (a 1200-baud warning arriving before a
        // successful open, an async open finishing late) would otherwise
        // leave the device painted offline over a working link for good --
        // nothing else would ever re-announce it.
        if (!m_reportedConnected) {
            qCInfo(lcConnection) << "link up but not reported, reconciling" << m_target;
            m_attemptInProgress = false;
            reportConnected(true);
        }
        return;
    }
    if (m_reportedConnected && !m_attemptInProgress) {
        // The mirror case: a drop that was never reported.
        qCInfo(lcConnection) << "link down but reported up, reconciling" << m_target;
        reportConnected(false);
    }
    if (m_attemptInProgress) {
        return;
    }
    if (m_inRecovery) {
        return;  // its BTP port is closed; m_recoveryPoll watches for it to leave
    }
    const qint64 now = m_backoffClock.elapsed();
    if (now < m_nextAttemptMs) {
        return;  // backing off after repeated failures -- see reconnectBackoffMs()
    }
    ++m_attemptsSinceUp;
    m_nextAttemptMs = now + reconnectBackoffMs(m_attemptsSinceUp, m_retryTimer->interval());
    QString attemptTarget = m_target;
    if (m_tcpTransport) {
        attemptTarget = QString("%1:%2").arg(m_tcpHost).arg(m_tcpPort);
#ifdef TRACEVIEW_ENABLE_BLE
    } else if (m_bleTransport) {
        attemptTarget = m_bleAddress;
#endif
    }
    qCInfo(lcConnection) << "attempting connect to" << attemptTarget;
    m_attemptInProgress = true;
    const quint64 attempt = ++m_attemptSerial;
    setConnectionPhase(ConnectionPhase::PreparingTransport);
    bool opening = false;
    if (m_serialTransport) {
#ifdef TRACEVIEW_ENABLE_SERIAL
        // A dongle's port is the hub; any other port is taken to be a robot's
        // own BTP port -- a direct, cleartext session like TCP/BLE minus the
        // key. See BtpBackend::setSerialRobotPeer().
        if (auto* btpBackend = qobject_cast<BtpBackend*>(m_backend)) {
            btpBackend->setSerialRobotPeer(!m_serialTransport->isDonglePort(m_target));
        }
        opening = m_serialTransport->open(m_target, m_baudRate);
#endif
    } else if (m_usbHidManager) {
#ifdef TRACEVIEW_ENABLE_USB_HID
        opening = m_usbHidManager->open(m_target);
#endif
    } else if (m_tcpTransport) {
        opening = m_tcpTransport->open(m_tcpHost, m_tcpPort);
#ifdef TRACEVIEW_ENABLE_BLE
    } else if (m_bleTransport) {
        opening = m_bleTransport->open(m_bleAddress);
#endif
    }
    // Refused on the spot. Most transports also say so through errorOccurred,
    // which already ended the attempt (and may have started another one).
    if (!opening && m_attemptInProgress && attempt == m_attemptSerial) {
        m_attemptInProgress = false;
        reportConnected(false);
    }
}

}  // namespace traceview
