#include "protocol/btpbackend.h"

#include <QDateTime>
#include <QRandomGenerator>
#include <QTimer>
#include <btp/codec.hpp>

#include <cstring>

#include "protocol/btpframe.h"
#include "protocol/btphandshake.h"
#include "protocol/btpsession.h"
#include "protocol/channelseal.h"
#include "protocol/clocksync.h"
#include "protocol/commandclient.h"
#include "protocol/hubbinder.h"
#include "protocol/manifestclient.h"
#include "protocol/manifeststore.h"
#include "protocol/monotonicclock.h"
#include "protocol/protocolrouter.h"
#include "protocol/subscriptionmanager.h"
#include "protocol/telemetrycatalog.h"
#include "protocol/telemetryfieldrouter.h"

namespace traceview {

namespace {

// object_ids within MessageType::Terminal (BTP docs/commands.md section 1).
// Each side of the wire keeps its own copy of these fixed constants.
constexpr quint16 kTerminalInObjectId = 0x0001;
constexpr quint16 kTerminalOutObjectId = 0x0002;

// object_id for CONTROL/MANIFEST_REQUEST -- same local-copy convention as the
// terminal ids above (mirrors ManifestClient's own kControlManifestRequest).
constexpr quint16 kControlManifestRequest = 0x0003;
constexpr quint16 kControlSessionClose = 0x000A;

// CONTROL answers the hub itself sends in the clear from its own caches (not
// end to end from the robot). On a keyed hub channel they are not a
// downgrade (onSessionFrameReceived()). Robot data never is on this list.
constexpr quint16 kControlManifestData = 0x0004;
constexpr quint16 kControlSubscribeResult = 0x0006;
constexpr quint16 kControlUnsubscribeResult = 0x0008;

bool isHubPlaintextControlResponse(const BtpFrame& frame) {
    if (frame.type != btp::MessageType::Control) {
        return false;
    }
    switch (frame.objectId) {
        case kControlManifestData:
        case kControlSubscribeResult:
        case kControlUnsubscribeResult:
            return true;
        default:
            return false;
    }
}

// The session handshake's replies, the only CONTROL a keyed direct TCP/BLE
// robot sends in the clear: they answer before any key is in use (BTP
// docs/encryption.md section 8), everything after them is sealed.
constexpr quint16 kControlHelloResult = 0x0002;
constexpr quint16 kControlSessionCloseResult = 0x000B;

bool isSessionHandshakeResponse(const BtpFrame& frame) {
    return frame.type == btp::MessageType::Control &&
           (frame.objectId == kControlHelloResult ||
            frame.objectId == kControlSessionCloseResult);
}

// session-and-terminal.md section 4.1. The dongle handles this request in
// its protocol loop immediately; 500 ms is the allowance for returning
// SESSION_CLOSE_RESULT and cleaning its queues before console ownership.
constexpr quint8 kCloseReasonClientShutdown = 0x02;
constexpr quint32 kCloseDrainTimeoutMs = 500;

// Idle time before a keepalive. Well under the negotiated 30 s watchdog (and
// 3x under an older dongle's 15 s), so one lost keepalive is never fatal.
constexpr int kKeepaliveIntervalMs = 5000;

// Direct TCP/BLE: the robot answers every keepalive, so the watchdog can be
// short. A robot that powers off leaves the TCP socket open with no FIN.
// Negotiated as the minimum of both HELLOs; 1.5 s keepalives allow two lost.
constexpr quint32 kDirectSessionTimeoutMs = 5000;
constexpr int kDirectKeepaliveIntervalMs = 1500;

// The dongle keepalive is a MANIFEST_REQUEST for a source_id that cannot
// exist: a small NOT_FOUND that ManifestClient discards. Not 0, the
// enumeration wildcard.
constexpr quint32 kKeepaliveSentinelSource = 0xFFFFFFFFu;

// After the catalog arrived, the child retry timer slows to this and keeps
// asking: a backstop for a robot reboot that hub.peers missed (the new
// described_boot_id triggers a re-subscribe).
constexpr int kChildCatalogBackstopMs = 20000;

// Robot online but no catalog after this many requests: say so in the status.
constexpr int kChildCatalogAttemptsBeforeWarning = 6;

// Retry cadence past the warning when no catalog ever arrived: slower than
// the 5 s fast path, faster than the backstop. Usually a startup race with
// the hub's own manifest prime.
constexpr int kChildCatalogNeverArrivedRetryMs = 8000;

// Sealed frames in a row that must fail to open before a link that already
// opened some is reported as having the wrong password. One bad frame among
// good ones is not a password problem.
constexpr int kUnopenedBeforeKeyRejected = 5;

// Where a BTP frame carries its MessageType, after magic and version.
constexpr int kFrameTypeOffset = 5;

quint32 randomNonZero() {
    quint32 value = 0;
    while (value == 0) {
        value = QRandomGenerator::global()->generate();
    }
    return value;
}

QString formatRateMillihz(quint32 millihz) {
    return QString::number(millihz / 1000.0, 'g', 4) + " Hz";
}

// The topic name if its schema is known, else the hex id pair.
QString topicLabelFor(const QVector<TelemetryTopicSchema>& schemas, quint32 sourceId,
                      quint16 topicId) {
    for (const TelemetryTopicSchema& schema : schemas) {
        if (schema.sourceId == sourceId && schema.topicId == topicId) {
            return schema.name;
        }
    }
    return QString("0x%1/0x%2")
        .arg(sourceId, 8, 16, QChar('0'))
        .arg(topicId, 4, 16, QChar('0'));
}

// Display strings of the wire enums, for catalogTopics().
QString encodingLabel(TelemetryEncoding encoding) {
    switch (encoding) {
        case TelemetryEncoding::Invalid:
            return QStringLiteral("invalid");
        case TelemetryEncoding::OpaqueBytes:
            return QStringLiteral("OPAQUE_BYTES");
        case TelemetryEncoding::Utf8:
            return QStringLiteral("UTF8");
        case TelemetryEncoding::JsonUtf8:
            return QStringLiteral("JSON_UTF8");
        case TelemetryEncoding::CsvUtf8:
            return QStringLiteral("CSV_UTF8");
        case TelemetryEncoding::PackedLe:
            return QStringLiteral("PACKED_LE");
        case TelemetryEncoding::TlvLe:
            return QStringLiteral("TLV_LE");
    }
    return QStringLiteral("unknown");
}

QString fieldTypeLabel(TelemetryFieldType type) {
    switch (type) {
        case TelemetryFieldType::UInt8:
            return QStringLiteral("uint8");
        case TelemetryFieldType::UInt16:
            return QStringLiteral("uint16");
        case TelemetryFieldType::UInt32:
            return QStringLiteral("uint32");
        case TelemetryFieldType::UInt64:
            return QStringLiteral("uint64");
        case TelemetryFieldType::Int8:
            return QStringLiteral("int8");
        case TelemetryFieldType::Int16:
            return QStringLiteral("int16");
        case TelemetryFieldType::Int32:
            return QStringLiteral("int32");
        case TelemetryFieldType::Int64:
            return QStringLiteral("int64");
        case TelemetryFieldType::Float32:
            return QStringLiteral("float32");
        case TelemetryFieldType::Float64:
            return QStringLiteral("float64");
        case TelemetryFieldType::Bool:
            return QStringLiteral("bool");
        case TelemetryFieldType::Enum8:
            return QStringLiteral("enum8");
        case TelemetryFieldType::Enum16:
            return QStringLiteral("enum16");
    }
    return QStringLiteral("unknown");
}

CatalogTopicInfo toCatalogTopicInfo(const TelemetryTopicSchema& schema) {
    CatalogTopicInfo info;
    info.sourceId = schema.sourceId;
    info.topicId = schema.topicId;
    info.schemaVersion = schema.schemaVersion;
    info.name = schema.name;
    info.encoding = encodingLabel(schema.encoding);
    info.fields.reserve(schema.fields.size());
    for (const TelemetryFieldSchema& field : schema.fields) {
        CatalogTopicField out;
        out.fieldId = field.fieldId;
        out.name = field.name;
        out.type = fieldTypeLabel(field.type);
        if (field.elementCount != 1) {
            out.type += field.isVariableLength()
                            ? QStringLiteral("[..%1]").arg(field.maxElementCount)
                            : QStringLiteral("[%1]").arg(field.elementCount);
        }
        out.unit = field.unit;
        out.minValue = field.minValue;
        out.maxValue = field.maxValue;
        info.fields.append(out);
    }
    return info;
}

}  // namespace

BtpBackend::BtpBackend(const btp::TransportLimits& transport, SessionStartMode sessionStartMode,
                                             QObject* parent)
        : BtpBackend(BtpSession::framingFor(transport), transport, sessionStartMode, parent) {}

BtpBackend::BtpBackend(BtpSession::Framing framing, const btp::TransportLimits& encodeProfile,
                                             SessionStartMode sessionStartMode, QObject* parent)
        : Backend(parent),
            m_terminalSourceId(randomNonZero()),
            m_terminalBootId(randomNonZero()),
            m_sessionStartMode(sessionStartMode) {
    // bytes -> BtpSession -> ProtocolRouter -> TelemetryFieldRouter. The
    // catalog starts empty; ManifestClient fills it from the wire.
    m_btpSession = new BtpSession(framing, encodeProfile, this);
    m_protocolRouter = new ProtocolRouter(this);
    m_telemetryCatalog = new TelemetryCatalog();
    m_telemetryFieldRouter = new TelemetryFieldRouter(m_telemetryCatalog, this);
    // Watches for the CONSOLE line; HELLO is onReadyForHello().
    m_btpHandshake = new BtpHandshake(this);
    m_clockSync = new ClockSync(m_btpSession, m_protocolRouter, this);
    m_subscriptionManager =
        new SubscriptionManager(m_btpSession, m_protocolRouter, m_telemetryCatalog, this);

    // `transport` before emplace(): Node sizes its receiver from it.
    // source_id/boot_id are only read by begin(), on the first connect.
    transport = encodeProfile;
    m_node = std::make_unique<BackendNode>(*this, kNodeReassemblyTimeoutMs);
    connect(m_btpSession, &BtpSession::frameBytesReceived, this, &BtpBackend::onRawFrameForNode);
    m_manifestClient = new ManifestClient(*m_node, m_telemetryCatalog, this);
    m_manifestClient->setAcceptFilter(
        [this](const btp::ManifestHeader& header) { return acceptsManifest(header); });
    connect(m_manifestClient, &ManifestClient::cachedManifestOutdated, this,
            &BtpBackend::storeManifest);
    m_nodeTickTimer = new QTimer(this);
    m_nodeTickTimer->setInterval(kNodeTickIntervalMs);
    connect(m_nodeTickTimer, &QTimer::timeout, this, &BtpBackend::onNodeTick);
    m_nodeTickTimer->start();

    // Inert until configure() names a target.
    m_commandClient = new CommandClient(*m_node, this);
    connect(m_commandClient, &CommandClient::statusMessage, this, &Backend::statusMessage);
    // Into the device's log panel, with zero identity/timestamp: the line is
    // TraceView's own, not a robot LOG frame.
    connect(m_commandClient, &CommandClient::logLine, this,
            [this](quint8 severity, const QString& text) {
                const quint32 robot = m_peerSourceId != 0 ? m_peerSourceId : m_sessionPeerSourceId;
                emit logReceived(0, robot, m_telemetryCatalog->sourceBootId(robot), 0, severity,
                                 text);
            });
    // The parent half of the hub: tells the dongle which robot each child
    // device is for. Inert on a child backend, which never calls into it.
    m_hubBinder = new HubBinder(m_btpSession, m_protocolRouter, this);
    connect(m_hubBinder, &HubBinder::statusMessage, this, &Backend::statusMessage);

    connect(m_btpSession, &BtpSession::bytesToWrite, this, &Backend::bytesToWrite);
    // Hub parent: every frame goes to all attached children unfiltered; each
    // HubTransport picks its own by source_id.
    connect(m_btpSession, &BtpSession::frameBytesReceived, this,
            &BtpBackend::hubFrameBytesReceived);

    // Restarted by every outbound frame, so it fires only when idle. Runs
    // while a session is established.
    m_keepaliveTimer = new QTimer(this);
    m_keepaliveTimer->setSingleShot(false);
    m_keepaliveTimer->setInterval(kKeepaliveIntervalMs);
    connect(m_keepaliveTimer, &QTimer::timeout, this, &BtpBackend::sendSessionKeepalive);

    // Hub child: see m_childCatalogRetryTimer.
    m_childCatalogRetryTimer = new QTimer(this);
    m_childCatalogRetryTimer->setSingleShot(false);
    m_childCatalogRetryTimer->setInterval(kKeepaliveIntervalMs);
    connect(m_childCatalogRetryTimer, &QTimer::timeout, this, [this] {
        if (m_peerSourceId == 0) {
            m_childCatalogRetryTimer->stop();
            return;
        }
        // Keeps running after the catalog arrived (see
        // kChildCatalogBackstopMs) until the transport goes down.
        m_manifestClient->requestCatalogFor(m_peerSourceId);
        if (!m_childCatalogReceived) {
            ++m_childCatalogAttempts;
            if (m_childCatalogAttempts == kChildCatalogAttemptsBeforeWarning) {
                if (m_peerOnline) {
                    emit statusMessage(
                        tr("Robot 0x%1 is online but its catalog has not arrived — check the "
                           "hub (hub -manifest)")
                            .arg(m_peerSourceId, 8, 16, QChar('0')).toUpper(),
                        8000, StatusSeverity::Warning);
                }
                // Leave the fast cadence so the link is not stalled; see
                // kChildCatalogNeverArrivedRetryMs. onPeerPresence() or a
                // reconnect re-arms the fast path.
                m_childCatalogRetryTimer->setInterval(kChildCatalogNeverArrivedRetryMs);
            }
        }
    });
    connect(m_btpSession, &BtpSession::bytesToWrite, this, [this](const QByteArray&) {
        if (m_keepaliveTimer != nullptr && m_keepaliveTimer->isActive()) {
            m_keepaliveTimer->start();  // real traffic just went out; reset the idle clock
        }
    });

    connect(m_btpHandshake, &BtpHandshake::consoleLineDetected, this, &BtpBackend::onConsoleLineDetected);
    connect(m_clockSync, &ClockSync::statusMessage, this, &Backend::statusMessage);
    // Through onSessionFrameReceived(), which opens sealed frames first.
    connect(m_btpSession, &BtpSession::frameReceived, this,
            &BtpBackend::onSessionFrameReceived);
    // Traffic monitor taps; inbound frames are still sealed.
    connect(m_btpSession, &BtpSession::frameReceived, this, [this](const BtpFrame& frame) {
        emit frameObserved(FrameDirection::Inbound, frame);
    });
    connect(m_btpSession, &BtpSession::frameSent, this, [this](const BtpFrame& frame) {
        emit frameObserved(FrameDirection::Outbound, frame);
    });
    connect(m_btpSession, &BtpSession::frameRejected, this, &BtpBackend::frameDecodeFailed);
    connect(m_protocolRouter, &ProtocolRouter::telemetrySampleReceived, m_telemetryFieldRouter,
            &TelemetryFieldRouter::onTelemetrySample);
    connect(m_telemetryFieldRouter, &TelemetryFieldRouter::fieldSample, this,
            &Backend::fieldSample);
    connect(m_telemetryFieldRouter, &TelemetryFieldRouter::arraySample, this,
            &Backend::arraySample);
    connect(m_telemetryFieldRouter, &TelemetryFieldRouter::sampleDecoded, this,
            &Backend::sampleComplete);
    connect(m_telemetryFieldRouter, &TelemetryFieldRouter::textSample, this,
            &Backend::textSample);
    connect(m_telemetryFieldRouter, &TelemetryFieldRouter::binarySample, this,
            &Backend::binarySample);
    // An unknown schema re-requests that source's manifest.
    connect(m_telemetryFieldRouter, &TelemetryFieldRouter::unknownSchema, m_manifestClient,
            &ManifestClient::onUnknownSchema);
    // Releases SUBSCRIBEs held back for lack of a boot_id.
    connect(m_manifestClient, &ManifestClient::catalogUpdated, m_subscriptionManager,
            &SubscriptionManager::onCatalogUpdated);
    connect(m_manifestClient, &ManifestClient::catalogUpdated, this, &Backend::catalogChanged);
    // A hub child has no HELLO_RESULT, so its robot's manifest provides the
    // card's reported identity. Child only: a console backend's identity is
    // the dongle's.
    connect(m_manifestClient, &ManifestClient::sourceDescribed, this,
            [this](quint32 sourceId, quint32 bootId, quint32 configRevision) {
                if (m_peerSourceId == 0 || sourceId != m_peerSourceId) {
                    return;
                }
                // The one place a robot reboot is acted on, however it was
                // noticed. The catalog already holds the new boot, so
                // re-SUBSCRIBE uses it.
                const bool rebooted =
                    m_childPeerBootId != 0 && bootId != 0 && bootId != m_childPeerBootId;
                m_childPeerBootId = bootId;
                m_childCatalogReceived = true;
                m_childCatalogAttempts = 0;
                m_childCatalogRetryTimer->setInterval(kChildCatalogBackstopMs);
                if (!m_childCatalogRetryTimer->isActive()) {
                    m_childCatalogRetryTimer->start();
                }
                if (rebooted) {
                    m_subscriptionManager->onPeerRebooted(sourceId);
                    emit statusMessage(
                        tr("Robot 0x%1 rebooted — catalog and subscriptions refreshed")
                            .arg(sourceId, 8, 16, QChar('0')).toUpper(),
                        5000, StatusSeverity::Success);
                }
                // No HELLO_RESULT behind a hub, so the manifest's
                // config_revision stands in for the version.
                emit deviceIdentified(
                    tr("config rev %1").arg(configRevision),
                    QString("0x%1").arg(sourceId, 8, 16, QChar('0')).toUpper());
            });
    // source_info of this backend's own device only: the robot for a child,
    // the dongle for the console backend (not robots in its enumeration).
    connect(m_manifestClient, &ManifestClient::sourceInfoReported, this,
            [this](quint32 sourceId, const QVector<DeviceInfoRecord>& info) {
                const quint32 mine = (m_peerSourceId != 0) ? m_peerSourceId : m_sessionPeerSourceId;
                if (mine != 0 && sourceId == mine) {
                    emit deviceInfoReported(info);
                }
                emit sourceInfoSeen(sourceId, info);
            });
    // Surface the granted rate; never assume it equals the request.
    connect(m_subscriptionManager, &SubscriptionManager::subscriptionRateLimited, this,
            [this](quint32 sourceId, quint16 topicId, quint32 requested, quint32 effective) {
                const QString label =
                    topicLabelFor(m_telemetryCatalog->allSchemas(), sourceId, topicId);
                emit statusMessage(tr("%1 limited to %2 (requested %3)")
                                       .arg(label, formatRateMillihz(effective),
                                            formatRateMillihz(requested)),
                                   8000, StatusSeverity::Warning);
            });
    connect(m_subscriptionManager, &SubscriptionManager::subscriptionRejected, this,
            [this](quint32 sourceId, quint16 topicId, quint8 status, quint16 errorCode) {
                const QString label =
                    topicLabelFor(m_telemetryCatalog->allSchemas(), sourceId, topicId);
                emit statusMessage(
                    tr("SUBSCRIBE rejected for %1 (status 0x%2, error 0x%3)")
                        .arg(label)
                        .arg(status, 2, 16, QChar('0'))
                        .arg(errorCode, 4, 16, QChar('0')),
                    8000, StatusSeverity::Error);
            });
    connect(m_subscriptionManager, &SubscriptionManager::staleBootReported, m_manifestClient,
            &ManifestClient::requestCatalogFor);
    connect(m_subscriptionManager, &SubscriptionManager::subscriptionsChanged, this,
            &Backend::subscriptionsChanged);
    connect(m_subscriptionManager, &SubscriptionManager::statusReceived, this,
            &Backend::statusReceived);

    // sendTerminalIn() sends, onTerminalFrameReceived() keeps TERMINAL_OUT.
    connect(m_protocolRouter, &ProtocolRouter::terminalFrameReceived, this,
            &BtpBackend::onTerminalFrameReceived);
    connect(m_protocolRouter, &ProtocolRouter::logFrameReceived, this,
            &BtpBackend::onLogFrameReceived);
}

BtpBackend::~BtpBackend() {
    // These children hold m_node by reference; they go before it does (QObject
    // would delete them only after the members).
    delete m_manifestClient;
    delete m_commandClient;
    delete m_telemetryCatalog;
}

// ---------------------------------------------------------------------------
// btp::NodeConfig -- m_node's own dependencies. See the class comment.
// ---------------------------------------------------------------------------

bool BtpBackend::send(const std::uint8_t* frame, std::size_t frame_size) {
    // m_node's frame is fully encoded already; sendRawFrame() only adds the
    // link framing (and feeds the monitor).
    return m_btpSession->sendRawFrame(
        QByteArray(reinterpret_cast<const char*>(frame), int(frame_size)));
}

bool BtpBackend::has_seal() const noexcept { return !m_endpointKey.isEmpty(); }

bool BtpBackend::seal(const btp::Header& header, std::uint16_t payload_size,
                      const std::uint8_t* plaintext, std::uint8_t* out) {
    // seal() sets ENCRYPTED on its header; m_node already did, so a copy
    // avoids a const_cast.
    btp::Header mutableHeader = header;
    const QByteArray sealed = ChannelSeal::seal(
        m_endpointKey, mutableHeader,
        QByteArray(reinterpret_cast<const char*>(plaintext), int(payload_size)));
    if (sealed.isEmpty()) {
        return false;
    }
    std::memcpy(out, sealed.constData(), static_cast<std::size_t>(sealed.size()));
    return true;
}

bool BtpBackend::has_open() const noexcept { return !m_endpointKey.isEmpty(); }

bool BtpBackend::open(const btp::Header& header, std::uint16_t sealed_size,
                      const std::uint8_t* sealed, std::uint8_t* out_plaintext) {
    const std::optional<QByteArray> plaintext = ChannelSeal::open(
        m_endpointKey, header, QByteArray(reinterpret_cast<const char*>(sealed), int(sealed_size)));
    if (!plaintext.has_value()) {
        return false;
    }
    std::memcpy(out_plaintext, plaintext->constData(), static_cast<std::size_t>(plaintext->size()));
    return true;
}

bool BtpBackend::accept_cleartext(const btp::Header& header) {
    BtpFrame frame;
    frame.type = header.type;
    frame.objectId = header.object_id;
    return m_peerSourceId != 0 && isHubPlaintextControlResponse(frame);
}

bool BtpBackend::seal_manifest_request(std::uint32_t /*target_source_id*/) {
    return m_peerSourceId == 0;
}

bool BtpBackend::has_manifest_cache() const noexcept {
    return ManifestStore::instance().enabled();
}

bool BtpBackend::manifest_load(std::uint32_t cached_source_id, btp::ByteView* out) {
    const QByteArray* stored = ManifestStore::instance().find(
        cached_source_id, cached_source_id == m_sessionPeerSourceId
                              ? ManifestStore::Origin::Direct
                              : ManifestStore::Origin::Relayed);
    if (stored == nullptr) {
        return false;
    }
    *out = btp::ByteView{reinterpret_cast<const std::uint8_t*>(stored->constData()),
                         static_cast<std::size_t>(stored->size())};
    return true;
}

void BtpBackend::manifest_store(std::uint32_t cached_source_id,
                                const btp::ManifestHeader& header, btp::ByteView payload) {
    if (!acceptsManifest(header)) {
        return;
    }
    storeManifest(cached_source_id, QByteArray(reinterpret_cast<const char*>(payload.data),
                                               int(payload.size)));
}

void BtpBackend::storeManifest(quint32 describedSource, const QByteArray& payload) {
    QString error;
    if (ManifestStore::instance().store(describedSource, payload, manifestOrigin(describedSource),
                                        &error)) {
        m_storeFailureReported = false;
    } else if (!m_storeFailureReported) {
        m_storeFailureReported = true;
        emit statusMessage(
            tr("The device's topic list could not be saved for offline use (%1)").arg(error), 8000,
            StatusSeverity::Warning);
    }
}

void BtpBackend::manifest_evict(std::uint32_t cached_source_id) {
    ManifestStore::instance().evict(cached_source_id, manifestOrigin(cached_source_id));
}

bool BtpBackend::acceptsManifest(const btp::ManifestHeader& header) const {
    if (m_nodeFrameSealed || m_peerSourceId == 0 || m_endpointKey.isEmpty()) {
        return true;
    }
    return header.described_source_id == m_peerSourceId &&
           header.request.request_source_id == m_terminalSourceId &&
           header.request.request_boot_id == m_terminalBootId;
}

ManifestStore::Origin BtpBackend::manifestOrigin(quint32 describedSource) const {
    return m_nodeFrameSealed || describedSource == m_sessionPeerSourceId
               ? ManifestStore::Origin::Direct
               : ManifestStore::Origin::Relayed;
}

// ---------------------------------------------------------------------------
// m_node's receive path. See the class comment.
// ---------------------------------------------------------------------------

void BtpBackend::onRawFrameForNode(quint32 /*sourceId*/, const QByteArray& raw) {
    const auto nowMs = static_cast<std::uint64_t>(MonotonicClock::nowMs());
    btp::DecodedFrame decoded{};
    // The node only consumes the session, manifest and command messages.
    // Everything else (telemetry, mostly) just proves the peer is alive: were
    // it handed over, its fragments would fill the two reassembly slots a
    // manifest needs. BtpSession already validated the frame.
    const auto type = static_cast<btp::MessageType>(quint8(raw.at(kFrameTypeOffset)));
    if (type != btp::MessageType::Control && type != btp::MessageType::Command) {
        decoded.header.type = type;
        if (m_node->initiator().on_frame(decoded, nowMs).event == btp::InitiatorEvent::TimedOut) {
            onNodeTimedOut();
        }
        return;
    }

    // Decoded again (never re-encoded) against the same ceiling BtpSession
    // used.
    if (btp::decode(reinterpret_cast<const std::uint8_t*>(raw.constData()),
                    static_cast<std::size_t>(raw.size()), btpReceiveLimits(),
                    &decoded) != btp::Error::Ok) {
        return;
    }

    btp::ReceivedMessage discard{};
    m_nodeFrameSealed = (decoded.header.flags & btp::kFlagEncrypted) != 0U;
    switch (m_node->receive(decoded, nowMs, &discard)) {
        case btp::NodeRx::InitiatorHandled:
            switch (m_node->initiator_event()) {
                case btp::InitiatorEvent::Connected:
                    onNodeConnected();
                    break;
                case btp::InitiatorEvent::Rejected:
                    onNodeConnectFailed(tr("HELLO rejected"));
                    break;
                case btp::InitiatorEvent::TimedOut:
                    onNodeTimedOut();
                    break;
                case btp::InitiatorEvent::Disconnected:
                case btp::InitiatorEvent::FrameAccepted:
                case btp::InitiatorEvent::None:
                    break;
            }
            break;
        case btp::NodeRx::CommandHandled:
            m_commandClient->notifyOutcome(CommandClient::OutcomeSource::Received);
            break;
        case btp::NodeRx::ManifestRejected:
            m_manifestClient->onManifestRejected(m_node->manifest_outcome());
            break;
        default:
            // BtpSession's path already delivered this frame.
            break;
    }
}

void BtpBackend::onNodeTick() {
    if (!m_node) {
        return;
    }
    m_node->tick(static_cast<std::uint64_t>(MonotonicClock::nowMs()));
    // tick() alone can produce an initiator TimedOut (no HELLO_RESULT within
    // kHelloTimeoutMs, or an established session gone quiet). A silent peer
    // never reaches onRawFrameForNode(), so this is the only place to see it.
    if (m_node->initiator_event() == btp::InitiatorEvent::TimedOut) {
        onNodeTimedOut();
    }
    // A command timeout also only shows up on tick().
    m_commandClient->notifyOutcome(CommandClient::OutcomeSource::Tick);
}

void BtpBackend::onNodeTimedOut() {
    if (m_sessionEstablished) {
        onNodeConnectFailed(tr("session watchdog: no traffic from the peer"));
        return;
    }
    // No HELLO_RESULT. Resend before giving up: the first HELLO on a serial
    // port is easily lost -- opening the port toggles DTR, which can reset
    // the ESP32 right as the HELLO goes out -- and closing the port to retry
    // would toggle it again.
    if (m_helloAttempts < kMaxHelloAttempts) {
        onReadyForHello();
        return;
    }
    onNodeConnectFailed(tr("no HELLO_RESULT after %1 attempts of %2 ms")
                            .arg(kMaxHelloAttempts)
                            .arg(kHelloTimeoutMs));
}

void BtpBackend::onReadyForHello() {
    ++m_helloAttempts;
    btp::Hello hello{};
    hello.role = 0x03;  // kRoleDesktop, session-and-terminal.md section 1.5
    // Every version btp::codec speaks, so the peer picks the real highest
    // common one (session-and-terminal.md section 1).
    hello.version_count = btp::kMaximumProtocolVersion - btp::kMinimumProtocolVersion + 1;
    for (quint8 v = btp::kMinimumProtocolVersion; v <= btp::kMaximumProtocolVersion; ++v) {
        hello.versions[v - btp::kMinimumProtocolVersion] = v;
    }
    hello.max_logical_payload = 4096;
    hello.max_inflight_reassemblies = 2;
    hello.max_subscriptions = 8;
    hello.max_dedup_entries = 16;
    // 30000 as bally_dongle's default (negotiated as the minimum). The
    // keepalive refreshes it; this covers a desktop gone without SESSION_CLOSE.
    hello.session_timeout_ms = m_sessionStartMode == SessionStartMode::DirectBtp
                                   ? kDirectSessionTimeoutMs
                                   : 30000;
    for (auto& octet : hello.peer_uuid) {
        // peer_uuid: random per run, non-zero.
        octet = static_cast<std::uint8_t>(QRandomGenerator::global()->bounded(1, 256));
    }
    hello.config_revision = 0;  // no manifest of our own

    const auto nowMs = static_cast<std::uint64_t>(MonotonicClock::nowMs());
    if (!m_node->connect(hello, nowMs, kHelloTimeoutMs)) {
        onNodeConnectFailed(tr("failed to encode or send HELLO"));
    }
}

void BtpBackend::onNodeConnected() {
    // selected_version must be one we offered (session-and-terminal.md
    // section 2). SessionInitiator does not check that, so we do.
    const btp::EffectiveLimits& limits = m_node->effective_limits();
    if (limits.selected_version < btp::kMinimumProtocolVersion ||
        limits.selected_version > btp::kMaximumProtocolVersion) {
        // Local-only teardown -- the peer sent something we are rejecting on
        // our own terms, not a SESSION_CLOSE worth telling it about.
        m_node->initiator().reset();
        onNodeConnectFailed(
            tr("HELLO_RESULT selected an unadvertised version %1").arg(limits.selected_version));
        return;
    }

    emit statusMessage(tr("BTP session established (HELLO_RESULT=SUCCESS)"), 5000,
                       StatusSeverity::Success);
    m_sessionClosing = false;
    m_sessionEstablished = true;
    const quint32 peerSourceId = m_node->connected_peer_source_id();
    if (m_sessionPeerSourceId != 0 && peerSourceId != m_sessionPeerSourceId) {
        m_manifestClient->forgetCatalog();  // the address or port leads to another device
    }
    m_sessionPeerSourceId = peerSourceId;
    // HELLO_RESULT names the current boot. Record it: MANIFEST_DATA is
    // skipped when the revision is unchanged, and SUBSCRIBE with an old boot
    // after a reboot is rejected as STALE_TARGET_BOOT.
    m_telemetryCatalog->registerSourceBootId(m_sessionPeerSourceId,
                                             m_node->connected_peer_boot_id());
    if (m_sessionStartMode == SessionStartMode::DirectBtp) {
        // Direct session: the peer is the robot, known only now. Configured
        // like a hub child's, so sendCommand() needs a key either way, except
        // on a robot's own serial port (cleartext, setSerialRobotPeer()).
        m_commandClient->configure(m_sessionPeerSourceId, m_telemetryCatalog, [this] {
            return m_cleartextDirectLink || !m_endpointKey.isEmpty();
        });
        m_commandClient->setLinkUp(true);
    }
    m_btpHandshake->onSessionEstablished();
    m_keepaliveTimer->setInterval(m_sessionStartMode == SessionStartMode::DirectBtp
                                      ? kDirectKeepaliveIntervalMs
                                      : kKeepaliveIntervalMs);
    m_keepaliveTimer->start();
    if (m_sessionStartMode == SessionStartMode::DirectBtp) {
        // Ask the robot for its catalog with the cached revision (or not at
        // all with "skip on HELLO" and a matching revision).
        m_manifestClient->onDirectSessionEstablished(m_sessionPeerSourceId);
    } else {
        m_manifestClient->onSessionEstablished(m_sessionPeerSourceId,
                                               m_node->connected_peer_config_revision());
    }
    m_subscriptionManager->onSessionEstablished();
    // Clock sync is a dongle shell command; robots have none.
    if (m_sessionStartMode != SessionStartMode::DirectBtp) {
        m_clockSync->onSessionEstablished(m_sessionPeerSourceId,
                                          m_node->connected_peer_boot_id());
    }
    // Re-sent on every session: the dongle's table is RAM-only.
    m_hubBinder->onSessionEstablished(m_sessionPeerSourceId, m_node->connected_peer_boot_id());
    // For display: the peer's source_id stands in for a device ID.
    emit deviceIdentified(
        tr("BTP/%1").arg(limits.selected_version),
        QString("0x%1").arg(m_sessionPeerSourceId, 8, 16, QChar('0')).toUpper());
}

void BtpBackend::onNodeConnectFailed(const QString& reason) {
    m_keepaliveTimer->stop();
    m_sessionEstablished = false;
    m_commandClient->setLinkUp(false);
    m_subscriptionManager->onSessionLost();
    emit statusMessage(tr("BTP handshake failed: %1").arg(reason), 8000, StatusSeverity::Error);
    emit sessionRecoveryNeeded();
}

void BtpBackend::onConsoleLineDetected() {
    // After our SESSION_CLOSE the CONSOLE line is confirmation; otherwise
    // (watchdog, someone at the bench) the session was lost.
    if (m_sessionClosing) {
        m_sessionClosing = false;
        return;
    }
    m_keepaliveTimer->stop();
    m_sessionEstablished = false;
    m_subscriptionManager->onSessionLost();
    emit statusMessage(tr("device returned to console (BTP/1 CONSOLE)"), 8000,
                       StatusSeverity::Error);
    emit sessionRecoveryNeeded();
}

// ---------------------------------------------------------------------------

void BtpBackend::feedBytes(const QByteArray& data) {
    m_btpSession->feedBytes(data);
    // Same raw bytes as BtpSession (it only looks for the CONSOLE line).
    m_btpHandshake->feedRawBytes(data);
}

void BtpBackend::setHubEndpoint(quint32 selfSourceId, quint32 peerSourceId,
                                const QByteArray& endpointKey) {
    if (m_peerSourceId != 0 && peerSourceId != m_peerSourceId) {
        m_manifestClient->forgetCatalog();
    }
    m_selfSourceId = selfSourceId;
    m_peerSourceId = peerSourceId;
    m_endpointKey = endpointKey;
    // Stable identity replacing the random one: the hub keys its bind table
    // on it. Before the first connect (begin() reads it once).
    if (selfSourceId != 0) {
        m_terminalSourceId = selfSourceId;
    }
    // Every sealed message shares this identity and nextEndpointSequence():
    // reusing an AEAD nonce is forbidden (encryption.md section 5.1).
    m_subscriptionManager->setEndpointIdentity(
        m_terminalSourceId, m_terminalBootId, endpointKey,
        [this] { return nextEndpointSequence(); });
    m_commandClient->configure(peerSourceId, m_telemetryCatalog,
                               [this] { return !m_endpointKey.isEmpty(); });
    // Cached topics, so the widget editors list them offline (no boot_id yet).
    m_manifestClient->primeFromCache(peerSourceId);
}

void BtpBackend::setDirectEndpointKey(const QByteArray& endpointKey) {
    // Identities stay as they are (see the header).
    m_endpointKey = endpointKey;
    // A keyed robot drops unsealed input after the handshake, so everything
    // is sealed (see the header). Unkeyed, all stays cleartext.
    if (endpointKey.isEmpty()) {
        m_subscriptionManager->setEndpointIdentity(0, 0, QByteArray(), {});
        return;
    }
    m_subscriptionManager->setEndpointIdentity(m_terminalSourceId, m_terminalBootId, endpointKey,
                                               [this] { return nextEndpointSequence(); });
}

void BtpBackend::setSerialRobotPeer(bool robot) {
    m_sessionStartMode = robot ? SessionStartMode::DirectBtp : SessionStartMode::Console;
    m_cleartextDirectLink = robot;
    setDirectEndpointKey(QByteArray());
}

bool BtpBackend::sealsDirectSession() const {
    return m_sessionStartMode == SessionStartMode::DirectBtp && !m_endpointKey.isEmpty();
}

quint32 BtpBackend::nextEndpointSequence() {
    std::uint32_t sequence = 0;
    // The endpoint m_node->command() uses too. The fallback is only for
    // before begin(), which nothing should hit.
    if (m_node && m_node->endpoint().reserve_sequence(&sequence)) {
        return sequence;
    }
    return ++m_endpointSequence;
}

void BtpBackend::sendSessionKeepalive() {
    if (!m_sessionEstablished) {
        return;  // session dropped between the timer firing and here
    }

    // The one catalog request of this session, or its answer, can be lost.
    // Besides the keepalive, not instead of it: a device that cannot answer
    // for its catalog still answers the keepalive below. Hub children have
    // m_childCatalogRetryTimer.
    m_manifestClient->retryOutstandingCatalog();

    // MANIFEST_REQUEST (commands.md 3.1: source_id, boot_id, revision, all
    // uint32_le) for a source that cannot exist; the dongle's NOT_FOUND
    // refreshes the watchdog. A direct robot ignores requests for other
    // sources, so it gets its own source_id with a wrong boot_id and answers
    // STALE_TARGET_BOOT, which ManifestClient discards.
    quint32 target = kKeepaliveSentinelSource;
    quint32 targetBoot = 0;
    if (m_sessionStartMode == SessionStartMode::DirectBtp && m_sessionPeerSourceId != 0) {
        target = m_sessionPeerSourceId;
        targetBoot = m_node->connected_peer_boot_id() + 1U;
        if (targetBoot == 0) {
            targetBoot = 1;  // 0 means "any boot" and would get the full catalog
        }
    }
    QByteArray payload;
    payload.reserve(12);
    for (quint32 v : {target, targetBoot, quint32(0)}) {
        payload.append(static_cast<char>(v & 0xFF));
        payload.append(static_cast<char>((v >> 8) & 0xFF));
        payload.append(static_cast<char>((v >> 16) & 0xFF));
        payload.append(static_cast<char>((v >> 24) & 0xFF));
    }

    // A keyed direct session seals it (its robot drops an unsealed one, BTP
    // 2.46.0), from the shared endpoint counter like every other sealed send.
    const bool sealed = sealsDirectSession();

    btp::Header header{};
    header.type = btp::MessageType::Control;
    header.flags = 0;
    header.source_id = m_terminalSourceId;  // this backend's own stable-per-run id
    header.boot_id = m_terminalBootId;
    header.sequence = sealed ? nextEndpointSequence() : ++m_sessionSequence;
    header.timestamp_us = static_cast<quint64>(QDateTime::currentMSecsSinceEpoch()) * 1000ULL;
    header.object_id = kControlManifestRequest;
    header.fragment_index = 0;
    header.fragment_count = 1;

    if (sealed) {
        payload = ChannelSeal::seal(m_endpointKey, header, payload);
        if (payload.isEmpty()) {
            return;
        }
    }

    const btp::Frame frame{header,
                           {reinterpret_cast<const std::uint8_t*>(payload.constData()),
                            static_cast<std::size_t>(payload.size())}};
    // Goes out through BtpSession like any other frame -- which also trips the
    // bytesToWrite hook and restarts m_keepaliveTimer for the next interval.
    m_btpSession->sendFrame(frame);
}

void BtpBackend::requestSourceCatalog(quint32 sourceId) {
    if (!m_sessionEstablished || sourceId == 0) {
        return;
    }
    m_manifestClient->requestCatalogFor(sourceId);
}

bool BtpBackend::requestSessionClose() {
    if (!m_sessionEstablished || m_sessionClosing || m_peerSourceId != 0) {
        return false;
    }

    QByteArray payload;
    payload.reserve(8);
    payload.append(static_cast<char>(kCloseReasonClientShutdown));
    payload.append(3, char(0));  // reserved
    for (int shift = 0; shift < 32; shift += 8) {
        payload.append(static_cast<char>((kCloseDrainTimeoutMs >> shift) & 0xFF));
    }

    btp::Header header{};
    header.type = btp::MessageType::Control;
    header.flags = 0;
    header.source_id = m_terminalSourceId;
    header.boot_id = m_terminalBootId;
    header.sequence = ++m_sessionSequence;
    header.timestamp_us = static_cast<quint64>(QDateTime::currentMSecsSinceEpoch()) * 1000ULL;
    header.object_id = kControlSessionClose;
    header.fragment_index = 0;
    header.fragment_count = 1;

    const btp::Frame frame{header,
                           {reinterpret_cast<const std::uint8_t*>(payload.constData()),
                            static_cast<std::size_t>(payload.size())}};
    if (!m_btpSession->sendFrame(frame)) {
        return false;
    }

    m_keepaliveTimer->stop();
    m_sessionClosing = true;
    m_sessionEstablished = false;
    return true;
}

void BtpBackend::bindHubChild(quint32 childSourceId, quint32 peerSourceId) {
    m_hubBinder->bindChild(childSourceId, peerSourceId);
}

void BtpBackend::unbindHubChild(quint32 childSourceId) {
    m_hubBinder->unbindChild(childSourceId);
}

void BtpBackend::sendCommand(const QByteArray& text) {
    // No guard: send() no-ops while unconfigured (the console session). Hub
    // children are configured by setHubEndpoint(), direct sessions in
    // onNodeConnected().
    m_commandClient->send(QString::fromUtf8(text));
}

void BtpBackend::runCommand(const QString& commandLine, CommandResultFn done) {
    m_commandClient->query(commandLine, std::move(done));
}

bool BtpBackend::sendControlCommand(const QString& controlId, const QByteArray& text,
                                    ControlCommandKind kind) {
    return m_commandClient->sendControl(controlId, QString::fromUtf8(text), kind);
}

void BtpBackend::onSessionFrameReceived(const BtpFrame& frame) {
    if ((frame.flags & btp::kFlagEncrypted) == 0U) {
        if (sealsDirectSession() && !isSessionHandshakeResponse(frame)) {
            // Keyed direct session: an unsealed frame past the handshake is a
            // downgrade or a spoof (no hub exemptions here).
            if (!m_unsealedDowngradeReported) {
                m_unsealedDowngradeReported = true;
                emit statusMessage(
                    tr("Dropped an unsealed frame on a sealed direct session "
                       "(check the robot's channel-B password)"),
                    6000, StatusSeverity::Warning);
            }
            return;
        }
        if (m_peerSourceId != 0 && !m_endpointKey.isEmpty() &&
            !isHubPlaintextControlResponse(frame)) {
            // Keyed hub channel: unsealed robot data is a downgrade or a
            // spoof. Drop it and say so once. The hub's own cleartext answers
            // are exempt above.
            if (!m_unsealedDowngradeReported) {
                m_unsealedDowngradeReported = true;
                emit statusMessage(
                    tr("Dropped an unsealed frame on a sealed hub channel "
                       "(check the robot's channel-B password)"),
                    6000, StatusSeverity::Warning);
            }
            return;
        }
        // Only robot data refreshes the liveness clock, not the hub's own
        // cleartext answers.
        if (m_peerSourceId != 0 && m_endpointKey.isEmpty() &&
            !isHubPlaintextControlResponse(frame)) {
            m_lastPeerDataFrameMs = MonotonicClock::nowMs();
        }
        m_protocolRouter->onFrameReceived(frame);
        return;
    }
    if (m_endpointKey.isEmpty()) {
        if (m_peerSourceId == 0 && m_sessionStartMode == SessionStartMode::Console) {
            // A dongle relaying its robots' sealed frames: they are for the
            // hub children (hubFrameBytesReceived()), not for this session.
            return;
        }
        reportKeyRejected(tr("the device encrypts its messages, and no password is set for it"));
        return;  // sealed frame, no key configured -- fail closed, never forward ciphertext
    }

    btp::Header header{};
    header.type = frame.type;
    header.flags = frame.flags;
    header.source_id = frame.sourceId;
    header.boot_id = frame.bootId;
    header.sequence = frame.sequence;
    header.timestamp_us = frame.timestampUs;
    header.object_id = frame.objectId;
    header.fragment_index = frame.fragmentIndex;
    header.fragment_count = frame.fragmentCount;

    const std::optional<QByteArray> plaintext =
        ChannelSeal::open(m_endpointKey, header, frame.payload);
    if (!plaintext.has_value()) {
        ++m_unopenedInARow;
        if (m_openedOnThisLink && m_unopenedInARow < kUnopenedBeforeKeyRejected) {
            return;  // a stray frame on a link whose key is known to work
        }
        reportKeyRejected(tr("its messages do not open with the password set (wrong password?)"));
        return;  // tag mismatch / wrong cipher / wrong key -- never deliver unauthenticated bytes
    }
    m_openedOnThisLink = true;
    m_unopenedInARow = 0;
    if (m_keyRejected) {
        m_keyRejected = false;
        emit keyRejected(false);
    }
    // Authenticated robot frame: proof it is alive
    // (lastPeerDataFrameMs()).
    m_lastPeerDataFrameMs = MonotonicClock::nowMs();

    BtpFrame opened = frame;
    opened.flags &= ~static_cast<quint16>(btp::kFlagEncrypted);
    opened.payload = *plaintext;
    m_protocolRouter->onFrameReceived(opened);
}

void BtpBackend::reportKeyRejected(const QString& why) {
    if (m_keyRejected) {
        return;  // once per link: every frame of the session fails the same way
    }
    m_keyRejected = true;
    emit statusMessage(tr("Can't read the device: %1").arg(why), 10000, StatusSeverity::Error);
    emit keyRejected(true);
}

void BtpBackend::onTransportConnectionChanged(bool connected) {
    m_openedOnThisLink = false;
    m_unopenedInARow = 0;
    if (m_keyRejected) {
        m_keyRejected = false;
        emit keyRejected(false);
    }
    if (connected) {
        m_sessionClosing = false;
        m_unsealedDowngradeReported = false;
        m_btpSession->reset();
        // Once ever, see m_nodeBegun.
        if (!m_nodeBegun) {
            source_id = m_terminalSourceId;
            boot_id = m_terminalBootId;
            m_node->begin();
            m_nodeBegun = true;
        }
        if (m_peerSourceId != 0) {
            // A hub child has no HELLO (see setHubEndpoint()): ask the robot
            // for its catalog and re-assert subscriptions now. No clock sync.
            m_childCatalogReceived = false;
            m_childCatalogAttempts = 0;
            m_childPeerBootId = 0;
            m_peerOnline = true;  // assume alive until hub.peers says otherwise
            m_lastPeerDataFrameMs = 0;  // no robot frame seen on this link yet
            m_childCatalogRetryTimer->setInterval(kKeepaliveIntervalMs);
            m_manifestClient->requestCatalogFor(m_peerSourceId);
            m_childCatalogRetryTimer->start();  // keep asking until it lands
            m_subscriptionManager->onSessionEstablished();
            m_commandClient->setLinkUp(true);
            return;
        }
        // HELLO goes out as soon as the link is usable, on every transport.
        m_btpHandshake->onSessionLost();
        m_helloAttempts = 0;
        onReadyForHello();
    } else {
        // No session, nothing to keep alive. The next sessionEstablished
        // re-arms it.
        if (m_keepaliveTimer != nullptr) {
            m_keepaliveTimer->stop();
        }
        if (m_childCatalogRetryTimer != nullptr) {
            m_childCatalogRetryTimer->stop();
        }
        m_childCatalogReceived = false;
        m_childCatalogAttempts = 0;
        m_childPeerBootId = 0;
        m_peerOnline = true;
        m_lastPeerDataFrameMs = 0;
        m_sessionEstablished = false;
        m_sessionClosing = false;
        m_btpHandshake->onSessionLost();
        m_commandClient->setLinkUp(false);
        // Local-only teardown for the next connect() -- no SESSION_CLOSE to
        // send, the transport is already gone.
        if (m_node) {
            m_node->initiator().reset();
        }
        // Forget grants, keep consumers: reconnecting re-subscribes.
        m_subscriptionManager->onSessionLost();
        // The bindings themselves are kept -- only the dongle's copy of them
        // died with the session, and resendAll() restores it on the next one.
        m_hubBinder->onSessionLost();
    }
}

void BtpBackend::onTransportWriteRejected(const QString& reason) {
    emit statusMessage(tr("transport rejected an outbound BTP frame: %1").arg(reason), 8000,
                       StatusSeverity::Error);
    emit sessionRecoveryNeeded();
}

void BtpBackend::onPeerPresence(bool online, quint32 bootId) {
    if (m_peerSourceId == 0) {
        return;  // not a hub child
    }
    const bool wasOnline = m_peerOnline;
    m_peerOnline = online;  // drives only the "waiting vs failed" status text
    m_commandClient->setPeerHeard(online);

    // Re-request the catalog only when:
    //  - the boot changed (robot power-cycled), or
    //  - no catalog ever arrived and the robot is now online (the hub can
    //    answer now; re-arm instead of waiting out the backed-off timer).
    // Same boot with a catalog in hand needs nothing: reacting to every blip
    // floods the hub. The re-subscribe happens in the sourceDescribed handler.
    const bool bootChanged =
        bootId != 0 && m_childPeerBootId != 0 && bootId != m_childPeerBootId;
    const bool catalogStillMissing = online && !m_childCatalogReceived;
    if (!bootChanged && !catalogStillMissing) {
        // Back on the same boot: re-subscribe now (idempotent) rather than at
        // the next renewal.
        if (online && !wasOnline) {
            m_subscriptionManager->onPeerReconnected(m_peerSourceId);
        }
        return;
    }
    // Fire once per reply in flight: this runs every second.
    const qint64 now = MonotonicClock::nowMs();
    if (now - m_lastPresenceCatalogRequestMs < 3000) {
        return;
    }
    m_lastPresenceCatalogRequestMs = now;

    m_childCatalogReceived = false;
    m_childCatalogAttempts = 0;
    m_childCatalogRetryTimer->setInterval(kKeepaliveIntervalMs);
    if (!m_childCatalogRetryTimer->isActive()) {
        m_childCatalogRetryTimer->start();
    }
    m_manifestClient->requestCatalogFor(m_peerSourceId);
}

bool BtpBackend::sendChildFrame(const QByteArray& alreadyEncoded) {
    // Pure forward: a child's frame must reach the wire as the child built it.
    return m_btpSession->sendRawFrame(alreadyEncoded);
}

void BtpBackend::sendTerminalIn(const QByteArray& bytes) {
    if (bytes.isEmpty()) {
        return;
    }

    // Sealed end to end on a hub child and on a keyed direct session;
    // unsealed to the dongle's own shell on the console backend.
    const bool sealed = (m_peerSourceId != 0) || sealsDirectSession();
    if (sealed && m_endpointKey.isEmpty()) {
        emit statusMessage(tr("terminal input not sent: endpoint key not configured"), 5000,
                           StatusSeverity::Warning);
        return;
    }

    // Chunks that stay one unfragmented message: the dongle caps a payload at
    // the negotiated 2048 and does not reassemble serial fragments.
    constexpr int kMaxTerminalChunk = 1024;
    for (int offset = 0; offset < bytes.size(); offset += kMaxTerminalChunk) {
        const QByteArray chunk = bytes.mid(offset, kMaxTerminalChunk);

        btp::Header header{};
        header.type = btp::MessageType::Terminal;
        header.flags = 0;
        header.source_id = m_terminalSourceId;
        header.boot_id = m_terminalBootId;
        // Sealed: the shared endpoint sequence (AEAD nonce). Unsealed: its own.
        header.sequence = sealed ? nextEndpointSequence() : ++m_sessionSequence;
        header.timestamp_us = static_cast<quint64>(QDateTime::currentMSecsSinceEpoch()) * 1000ULL;
        header.object_id = kTerminalInObjectId;
        header.fragment_index = 0;
        header.fragment_count = 1;

        QByteArray payload = chunk;
        if (sealed) {
            payload = ChannelSeal::seal(m_endpointKey, header, chunk);
            if (payload.isEmpty()) {
                emit statusMessage(tr("terminal input not sent: failed to seal"), 5000,
                                   StatusSeverity::Error);
                return;
            }
        }

        const btp::Frame frame{header,
                               {reinterpret_cast<const std::uint8_t*>(payload.constData()),
                                static_cast<std::size_t>(payload.size())}};
        m_btpSession->sendFrame(frame);
    }
}

void BtpBackend::onTerminalFrameReceived(const traceview::BtpFrame& frame) {
    // Only TERMINAL_OUT; TERMINAL_IN from other tools is not ours.
    if (frame.objectId == kTerminalOutObjectId) {
        emit terminalDataReceived(frame.payload);
    }
}

void BtpBackend::onLogFrameReceived(const traceview::BtpFrame& frame) {
    // LOG's object_id is the severity (traceview::LogSeverity).
    emit logReceived(frame.timestampUs, frame.sourceId, frame.bootId, frame.sequence,
                     static_cast<quint8>(frame.objectId), QString::fromUtf8(frame.payload));
}

quint64 BtpBackend::addSubscriber(quint32 sourceId, quint16 topicId, quint32 requestedRateMillihz) {
    return m_subscriptionManager->addSubscriber(sourceId, topicId, requestedRateMillihz);
}

quint64 BtpBackend::updateSubscriber(quint64 handle, quint32 sourceId, quint16 topicId,
                                     quint32 requestedRateMillihz) {
    return m_subscriptionManager->updateSubscriber(handle, sourceId, topicId, requestedRateMillihz);
}

void BtpBackend::removeSubscriber(quint64 handle) {
    m_subscriptionManager->removeSubscriber(handle);
}

QVector<TopicSubscriptionState> BtpBackend::subscriptions() const {
    return m_subscriptionManager->subscriptions();
}

QVector<StatusTopicRecord> BtpBackend::topicStatuses() const {
    return m_subscriptionManager->topicStatuses();
}

QVector<CatalogTopicInfo> BtpBackend::catalogTopics() const {
    QVector<CatalogTopicInfo> result;
    const QVector<TelemetryTopicSchema> schemas = m_telemetryCatalog->allSchemas();
    result.reserve(schemas.size());
    for (const TelemetryTopicSchema& schema : schemas) {
        result.append(toCatalogTopicInfo(schema));
    }
    return result;
}

bool BtpBackend::cachedDescription(quint32 sourceId, QVector<CatalogTopicInfo>* topics,
                                   QVector<DeviceInfoRecord>* info) {
    QVector<TelemetryTopicSchema> schemas;
    if (!ManifestClient::readCached(sourceId, &schemas, info)) {
        return false;
    }
    topics->clear();
    topics->reserve(schemas.size());
    for (const TelemetryTopicSchema& schema : schemas) {
        topics->append(toCatalogTopicInfo(schema));
    }
    return true;
}

}  // namespace traceview
