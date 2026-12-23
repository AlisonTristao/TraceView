#pragma once

#include <QByteArray>
#include <btp/codec.hpp>
#include <btp/messages.hpp>
#include <btp/node.hpp>
#include <memory>
#include <optional>

#include "backend/backend.h"
// Not forward-declarable: BtpSession::Framing appears in the constructor
// signature below (BtpSession itself is still only held by pointer).
#include "protocol/btpsession.h"
#include "protocol/commandclient.h"
#include "protocol/manifeststore.h"

class QTimer;

namespace traceview {

class ProtocolRouter;
class TelemetryCatalog;
class TelemetryFieldRouter;
class BtpHandshake;
class ManifestClient;
class SubscriptionManager;
class ClockSync;
class HubBinder;
struct BtpFrame;

// The Backend (backend/backend.h) for BTP. Owns and wires the client stack:
// BtpSession (framing, CRC, reassembly), ProtocolRouter (dispatch by type),
// BtpHandshake (CONSOLE line watch), btp::Node m_node, ManifestClient
// (MANIFEST_DATA -> TelemetryCatalog), TelemetryFieldRouter (decode, fan out
// by field), SubscriptionManager, CommandClient, ClockSync and HubBinder.
//
// m_node handles what fits its one-peer model: HELLO (connect(); a hub child
// never says HELLO, see setHubEndpoint()), COMMAND_REQUEST/RESULT
// (CommandClient), MANIFEST_REQUEST/DATA and the manifest cache
// (ManifestClient), and the one sequence counter every sealed message shares
// (nextEndpointSequence()). SubscriptionManager stays outside it and sends
// through BtpSession: it folds many widgets into one SUBSCRIBE per topic and
// changes the rate of a pending one, which btp::SubscriptionClient cannot.
//
// Every frame takes two paths: BtpSession's reassembly -> onSessionFrameReceived
// -> ProtocolRouter, and, per fragment, onRawFrameForNode() -> m_node->receive().
// Whatever m_node does not handle comes back Complete/DroppedFrame and is
// ignored there.
class BtpBackend : public Backend, public btp::NodeConfig {
    Q_OBJECT

public:
    // Who answers the HELLO: Console = a dongle (catalog enumeration, clock
    // sync, hub bindings), DirectBtp = the robot itself (TCP, BLE, or its own
    // serial port, see setSerialRobotPeer()).
    enum class SessionStartMode { Console, DirectBtp };

    // `framing`/`encodeProfile`: BtpSession's two axes (btpsession.h).
    // DeviceConnection derives them from the Device's TransportType.
    BtpBackend(BtpSession::Framing framing, const btp::TransportLimits& encodeProfile,
               SessionStartMode sessionStartMode = SessionStartMode::Console,
               QObject* parent = nullptr);
    // Framing implied by the profile (Serial, UsbHid).
    explicit BtpBackend(const btp::TransportLimits& transport = btp::kSerialTransport,
                        SessionStartMode sessionStartMode = SessionStartMode::Console,
                        QObject* parent = nullptr);
    // Declared (rather than left implicit) because m_telemetryCatalog is a
    // plain (non-QObject) heap object this class owns and frees itself.
    ~BtpBackend() override;

    quint64 addSubscriber(quint32 sourceId, quint16 topicId, quint32 requestedRateMillihz) override;
    quint64 updateSubscriber(quint64 handle, quint32 sourceId, quint16 topicId,
                             quint32 requestedRateMillihz) override;
    void removeSubscriber(quint64 handle) override;
    QVector<TopicSubscriptionState> subscriptions() const override;
    QVector<StatusTopicRecord> topicStatuses() const override;
    QVector<CatalogTopicInfo> catalogTopics() const override;

    // What `sourceId` described on its last connection (ManifestStore), in
    // catalogTopics()'s shape plus source_info. False when nothing is cached.
    static bool cachedDescription(quint32 sourceId, QVector<CatalogTopicInfo>* topics,
                                  QVector<DeviceInfoRecord>* info);

    // --- Hub parent role: relaying for robots behind a dongle ------------
    //
    // One HubTransport (core/hubtransport.h) per child attaches here and claims
    // the frames whose source_id is its robot's. BTP-only, so not on Backend.

    // A child's already-encoded frame, framing added only
    // (BtpSession::sendRawFrame()).
    bool sendChildFrame(const QByteArray& alreadyEncoded);

    // --- Hub child role: one robot, end to end, through a hub -------------
    //
    // `selfSourceId` is this device's wire identity and must be stable across
    // runs (devices/device.h hubChannelSourceId()); `peerSourceId` is the robot.
    // As a child:
    //  - No HELLO: bally_OS accepts only MANIFEST_REQUEST, SUBSCRIBE and
    //    UNSUBSCRIBE over the radio. The manifest request and subscriptions
    //    start when the transport comes up instead.
    //  - No clock sync (that is a dongle shell command).
    //
    // Call before the first onTransportConnectionChanged(true): m_node->begin()
    // latches the wire identity on that first connect.
    //
    // `endpointKey` is deriveChannelKey(Device::peerPassword). Empty: sealed
    // sends refuse to go out and ENCRYPTED frames are dropped.
    void setHubEndpoint(quint32 selfSourceId, quint32 peerSourceId, const QByteArray& endpointKey);

    // --- Direct session role: TCP or BLE to the robot itself ---------------
    //
    // Not a hub child, and must not use setHubEndpoint(): the robot speaks
    // HELLO here, and the node's random per-run identity is fine (no hub bind
    // table). What it shares with a keyed hub child is the key discipline:
    //  - Outbound: everything is sealed with key E from the shared endpoint
    //    counter (SUBSCRIBE/UNSUBSCRIBE, MANIFEST_REQUEST, TERMINAL_IN, the
    //    keepalive, COMMAND_REQUEST).
    //  - Inbound: unsealed frames are dropped, except HELLO_RESULT and
    //    SESSION_CLOSE_RESULT, which come before any key.
    //
    // Same key as setHubEndpoint() (one password per device). Empty: nothing
    // is sealed, sealed replies are dropped, unsealed frames accepted (only
    // works with an unkeyed robot). Call before the first connect.
    void setDirectEndpointKey(const QByteArray& endpointKey);

    // Serial only: the port is a robot's own BTP port (bally_OS comm_mode
    // "serial") rather than a dongle's. A direct session, but cleartext:
    // bally_OS never seals that link, so no key is used. Call before opening.
    void setSerialRobotPeer(bool robot);
    // What setSerialRobotPeer() last set: a robot's own serial port, where
    // control commands go out as COMMAND_REQUEST (SerialWidgetBridge).
    bool isSerialRobotPeer() const {
        return m_cleartextDirectLink;
    }

    // On the parent's backend: tells the dongle which robot a child speaks to
    // (see HubBinder).
    void bindHubChild(quint32 childSourceId, quint32 peerSourceId);
    void unbindHubChild(quint32 childSourceId);

    // Best-effort graceful teardown for the console-facing serial session.
    // Emits CONTROL/SESSION_CLOSE (CLIENT_SHUTDOWN) exactly once while a
    // session is established; the owner must drain the transport's pending
    // writes before physically closing it. Returns true only when a frame was
    // emitted. Hub-channel children have no console session and return false.
    bool requestSessionClose();

    // Asks for one source's manifest (with the cached revision). On a hub's
    // backend the dongle answers from its cache: how a robot heard after the
    // enumeration gets its source_info read. Ignored for 0.
    void requestSourceCatalog(quint32 sourceId);

    // Zero unless setHubEndpoint() made this a child.
    quint32 peerSourceId() const {
        return m_peerSourceId;
    }

    // Hub child only (else 0): MonotonicClock ms of the last frame that really
    // came from the robot (AEAD-opened, or forwarded on an unkeyed child). The
    // hub's own cached answers do not count. MainWindow polls it for the
    // card's presence dot.
    qint64 lastPeerDataFrameMs() const {
        return m_lastPeerDataFrameMs;
    }

    // ---- btp::NodeConfig -- m_node's own dependencies, see the class comment ----
    bool send(const std::uint8_t* frame, std::size_t frame_size) override;
    bool has_seal() const noexcept override;
    bool seal(const btp::Header& header, std::uint16_t payload_size,
              const std::uint8_t* plaintext, std::uint8_t* out) override;
    bool has_open() const noexcept override;
    bool open(const btp::Header& header, std::uint16_t sealed_size,
              const std::uint8_t* sealed, std::uint8_t* out_plaintext) override;
    // A keyed hub child still gets the hub's own control answers in the clear
    // (isHubPlaintextControlResponse()).
    bool accept_cleartext(const btp::Header& header) override;
    // A hub child's MANIFEST_REQUEST goes in the clear: the dongle's cache
    // answers it without key E. Everyone else follows has_seal().
    bool seal_manifest_request(std::uint32_t target_source_id) override;
    // Manifest cache, backed by ManifestStore::instance();
    // has_manifest_cache() follows the Settings toggle.
    bool has_manifest_cache() const noexcept override;
    bool manifest_load(std::uint32_t cached_source_id, btp::ByteView* out) override;
    void manifest_store(std::uint32_t cached_source_id, const btp::ManifestHeader& header,
                        btp::ByteView payload) override;
    void manifest_evict(std::uint32_t cached_source_id) override;

signals:
    // Raw octets of each received fragment, for hub children
    // (BtpSession::frameBytesReceived()).
    void hubFrameBytesReceived(quint32 sourceId, const QByteArray& raw);

    // source_info (commands.md 3.12) for any source this session described.
    // On a hub's backend, how robots report their names to the hub-peer picker.
    void sourceInfoSeen(quint32 sourceId, const QVector<traceview::DeviceInfoRecord>& info);

    // For the BTP traffic monitor only: every frame in and out, and every
    // decode failure. Inbound frames are still sealed (the monitor opens them
    // with a typed password).
    void frameObserved(traceview::FrameDirection direction, const traceview::BtpFrame& frame);
    void frameDecodeFailed(const QString& reason);

public slots:
    void feedBytes(const QByteArray& data) override;
    void onTransportConnectionChanged(bool connected) override;
    void onTransportWriteRejected(const QString& reason) override;
    void sendTerminalIn(const QByteArray& bytes) override;
    void sendCommand(const QByteArray& text) override;
    void onPeerPresence(bool online, quint32 bootId) override;

public:
    void runCommand(const QString& commandLine, CommandResultFn done) override;
    bool sendControlCommand(const QString& controlId, const QByteArray& text,
                            ControlCommandKind kind) override;

private:
    // Once per link: the device's sealed frames don't open with our key.
    void reportKeyRejected(const QString& why);
    bool m_keyRejected = false;
    // Since the link came up: a sealed frame opened, and failures since then.
    bool m_openedOnThisLink = false;
    int m_unopenedInARow = 0;

private:
    // Slots/SlotBytes bound what m_node reassembles itself: SlotBytes is the
    // largest logical manifest (commands.md section 6), which also covers an
    // unfragmented TCP frame. No catalog, subscriptions or served commands. ScratchBytes holds an encoded
    // COMMAND_REQUEST: 20-byte prefix + a shell line (512 max on the robots).
    // MaxCommands: requests outstanding at once (CommandClient).
    using BackendNode =
        btp::StaticNode</*Slots=*/2, /*SlotBytes=*/btp::kMaxLogicalManifest, /*SealBytes=*/1024,
                        /*ScratchBytes=*/600, /*CatalogTopics=*/1, /*CatalogFields=*/1,
                        /*CatalogStringBytes=*/16, /*MaxSubscriptions=*/1,
                        /*MaxCommands=*/CommandClient::kMaxOutstanding, /*CommandBytes=*/16,
                        /*CatalogSourceInfo=*/0>;
    static constexpr std::uint64_t kNodeReassemblyTimeoutMs = 4000U;
    // How long connect() waits for HELLO_RESULT (spec: 2000 ms, plus slack).
    static constexpr std::uint64_t kHelloTimeoutMs = 3000U;
    // HELLOs per connection before the port is recycled. Fits inside
    // DeviceLinkCycler::kAttemptMs.
    static constexpr int kMaxHelloAttempts = 3;
    // Drives m_node->tick() (connection watchdog, command timeout) even when
    // no bytes are arriving to piggyback it on.
    static constexpr int kNodeTickIntervalMs = 250;

    void onTerminalFrameReceived(const traceview::BtpFrame& frame);
    // Every LOG frame as Backend::logReceived(). bally_OS sends one record
    // per unfragmented frame, so each frame is one complete line.
    void onLogFrameReceived(const traceview::BtpFrame& frame);
    // Whether a manifest may be used at all. On a keyed hub child the dongle's
    // own answers come unsealed, so one that is must answer this backend's
    // request and describe its robot.
    bool acceptsManifest(const btp::ManifestHeader& header) const;
    // Whose word a manifest about `describedSource` in the frame being
    // received is: the session peer's own, or a dongle's.
    ManifestStore::Origin manifestOrigin(quint32 describedSource) const;
    // Reports a failure once, until a write works again.
    void storeManifest(quint32 describedSource, const QByteArray& payload);
    bool m_storeFailureReported = false;
    // Between BtpSession and ProtocolRouter: opens ENCRYPTED frames under
    // m_endpointKey (dropped if that fails or there is no key). A keyed hub
    // child also drops unsealed frames: the robot seals everything on channel
    // B, so one is a downgrade or a spoof. The console backend forwards the
    // dongle's cleartext channel A as is.
    void onSessionFrameReceived(const traceview::BtpFrame& frame);
    // A keyed direct TCP/BLE session, see setDirectEndpointKey().
    bool sealsDirectSession() const;
    // The one counter every sealed message draws from: (source, boot,
    // sequence) is the AEAD nonce and must never repeat. The same
    // btp::Endpoint m_node->command() uses.
    quint32 nextEndpointSequence();
    // One benign frame to refresh the dongle's inactivity watchdog, only
    // after a whole interval with nothing else sent.
    void sendSessionKeepalive();

    // m_node's feed (see the class comment): decodes one Control or Command
    // fragment again and hands it to m_node->receive(). The rest only renews
    // the session watchdog.
    void onRawFrameForNode(quint32 sourceId, const QByteArray& raw);
    // Sends HELLO through m_node->connect(): when the transport comes up and
    // again from onNodeTimedOut().
    void onReadyForHello();
    // m_node's initiator timed out: the session watchdog on a live session,
    // or no HELLO_RESULT yet -- resent up to kMaxHelloAttempts times first.
    void onNodeTimedOut();
    void onNodeConnected();
    void onNodeConnectFailed(const QString& reason);
    // The dongle dropped back to console: session lost, unless we asked
    // (m_sessionClosing).
    void onConsoleLineDetected();
    // m_node->tick(), then CommandClient::notifyOutcome() for timeouts.
    void onNodeTick();

    BtpSession* m_btpSession;
    ProtocolRouter* m_protocolRouter;
    TelemetryCatalog* m_telemetryCatalog;
    TelemetryFieldRouter* m_telemetryFieldRouter;
    BtpHandshake* m_btpHandshake;
    ManifestClient* m_manifestClient;
    SubscriptionManager* m_subscriptionManager;
    ClockSync* m_clockSync;
    CommandClient* m_commandClient;
    // Parent side only. Here because bindings are re-sent on every session.
    HubBinder* m_hubBinder;

    // Holds `*this` (the NodeConfig) by reference. Built in the constructor
    // body, after the NodeConfig fields are set; on the heap because
    // SlotBytes makes it ~200 KB.
    std::unique_ptr<BackendNode> m_node;
    // begin() latches the identity and resets the sequence to 1, so it runs
    // once per object: again on reconnect would reuse AEAD nonces.
    bool m_nodeBegun = false;
    // Whether the frame m_node is handling now came sealed.
    bool m_nodeFrameSealed = false;
    QTimer* m_nodeTickTimer = nullptr;

    // This backend's own wire identity: random and non-zero, once per object.
    // setHubEndpoint() replaces it with the stable hub child identity, which
    // every sealed send then uses.
    quint32 m_terminalSourceId;
    quint32 m_terminalBootId;
    quint32 m_endpointSequence = 0;  // fallback only -- see nextEndpointSequence()

    // Session keepalive. Console backend only.
    QTimer* m_keepaliveTimer = nullptr;
    bool m_sessionEstablished = false;
    // Sequence for unsealed TERMINAL_IN, keepalive and SESSION_CLOSE on the
    // console path, separate from nextEndpointSequence().
    quint32 m_sessionSequence = 0;
    bool m_sessionClosing = false;
    SessionStartMode m_sessionStartMode = SessionStartMode::Console;
    // A direct session on a link the robot never seals -- see
    // setSerialRobotPeer().
    bool m_cleartextDirectLink = false;
    // HELLOs sent since the transport last came up -- see onNodeTimedOut().
    int m_helloAttempts = 0;

    // Both zero for the console backend, both set for a hub child (BTP
    // reserves source_id 0).
    quint32 m_selfSourceId = 0;
    quint32 m_peerSourceId = 0;
    QByteArray m_endpointKey;

    // Who HELLO_RESULT came from (onNodeConnected()): tells the dongle's own
    // source_info apart from a robot's seen in the enumeration.
    quint32 m_sessionPeerSourceId = 0;

    // Reports the unsealed-frame warning once per link-up, not per frame.
    bool m_unsealedDowngradeReported = false;

    // Hub child only: re-asks for the manifest on a slow tick until it
    // arrives. The dongle's cache is empty until it primed the robot itself,
    // so a child connecting first (after a reboot) gets NOT_FOUND.
    QTimer* m_childCatalogRetryTimer = nullptr;
    bool m_childCatalogReceived = false;

    // Hub child only. m_peerOnline (from onPeerPresence()) picks the
    // "waiting vs failed" status text. m_childPeerBootId is the boot of the
    // last MANIFEST_DATA (0 = none), compared to detect a reboot.
    bool m_peerOnline = true;
    quint32 m_childPeerBootId = 0;
    // See lastPeerDataFrameMs(); reset on each link-up.
    qint64 m_lastPeerDataFrameMs = 0;
    // Rate-limits the boot-change-triggered catalog re-request in
    // onPeerPresence(), which is fed by a 1 Hz reconcile.
    qint64 m_lastPresenceCatalogRequestMs = 0;
    // MANIFEST_REQUESTs since the catalog last arrived, for the status text.
    int m_childCatalogAttempts = 0;
};

}  // namespace traceview
