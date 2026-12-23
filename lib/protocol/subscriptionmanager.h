#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QVector>
#include <QtGlobal>
#include <functional>

#include "protocol/statusreport.h"
#include "telemetry/subscriptionstate.h"

namespace traceview {

class BtpSession;
class ProtocolRouter;
class TelemetryCatalog;
struct BtpFrame;

// Folds every consumer's interest in a topic into one wire SUBSCRIBE per
// (source_id, topic_id) (commands.md section 4). A reference count: widgets
// bind to fields, but the wire carries whole topics.
//   - The first consumer sends SUBSCRIBE at the highest rate any consumer wants.
//   - Another consumer sends nothing unless it wants a higher rate (a new
//     SUBSCRIBE replaces the old one atomically).
//   - A consumer leaving sends nothing, or a rate-lowering SUBSCRIBE if it held
//     the top rate; the last one sends UNSUBSCRIBE.
//
// Consumers are opaque handles, no widget types (QtCore only).
//
// Grants belong to a session: onSessionEstablished() re-subscribes the live
// consumers, onSessionLost() forgets grants but keeps consumers, and nothing
// is sent in between. Leases are
// renewed while a consumer exists. Also reads CONTROL/STATUS (sections 5/5.1)
// for the per-topic effective rate/bytes/drops of a status_version 2 peer.
class SubscriptionManager : public QObject {
    Q_OBJECT

public:
    // About the HELLO session timeout, so a quiet link's grant expires at
    // roughly the time the session would be considered dead.
    static constexpr quint32 kRequestedLeaseMs = 15000;

    explicit SubscriptionManager(BtpSession* session, ProtocolRouter* router,
                                 TelemetryCatalog* catalog, QObject* parent = nullptr);

    // Registers a consumer and returns a never-reused handle, or 0 (nothing
    // registered, no traffic) when any argument is zero.
    quint64 addSubscriber(quint32 sourceId, quint16 topicId, quint32 requestedRateMillihz);

    // Moves a consumer to another topic/rate. Returns the handle to keep:
    // `handle` if unchanged, a new one otherwise, 0 if the binding is empty.
    // `handle` 0 is the same as addSubscriber().
    quint64 updateSubscriber(quint64 handle, quint32 sourceId, quint16 topicId,
                             quint32 requestedRateMillihz);

    // Drops a consumer (0 or unknown handles are ignored).
    void removeSubscriber(quint64 handle);

    // Current per-topic view, for display. Only topics with at least one live
    // consumer (or an in-flight request for one) appear.
    QVector<TopicSubscriptionState> subscriptions() const;

    // Last per-topic metrics from a status_version 2 STATUS (empty for v1).
    QVector<StatusTopicRecord> topicStatuses() const;

    // Whole last STATUS payload, v1 or v2 (all zeroes before the first one).
    const StatusReport& lastStatus() const {
        return m_lastStatus;
    }

    // Re-sends SUBSCRIBE for grants due for renewal. Run by a 1 s timer;
    // `nowMs` is explicit for tests.
    void renewDueSubscriptions(qint64 nowMs);

    // Hub-channel device (BtpBackend::setHubEndpoint()): send as that
    // device's identity and seal under `endpointKey` (channel B, key E). An
    // empty key refuses to send rather than go to a robot in the clear.
    // `nextSequence` must be the counter shared by every sealed message of
    // this backend (it is part of the AEAD nonce). `selfSourceId` 0 restores
    // the private, unsealed identity used toward a dongle.
    void setEndpointIdentity(quint32 selfSourceId, quint32 selfBootId,
                             const QByteArray& endpointKey,
                             std::function<quint32()> nextSequence);

public slots:
    // A fresh BTP session came up: every subscription_id from the previous
    // one is void, so re-subscribe everything that still has a consumer.
    void onSessionEstablished();

    // The session/transport went away. Grants are forgotten (they died with
    // the session), consumers are not -- reconnecting re-subscribes them.
    void onSessionLost();

    // One source rebooted while the session stayed up (a hub child's robot
    // power-cycled): its grants are void, so re-subscribe its live consumers.
    // TelemetryCatalog must already hold the new boot_id.
    void onPeerRebooted(quint32 sourceId);

    // The hub saw this source go offline and back without a reboot:
    // re-subscribe now instead of at the next renewal (SUBSCRIBE is
    // idempotent at the robot).
    void onPeerReconnected(quint32 sourceId);

    // From ManifestClient::catalogUpdated: sends SUBSCRIBEs held back until
    // MANIFEST_DATA supplied the source's boot_id.
    void onCatalogUpdated();

signals:
    // Any change to a topic's state (grant, rejection, rate change,
    // subscriber count) -- a UI refresh hook, coarse on purpose.
    void subscriptionsChanged();
    // The source granted less than was asked for.
    void subscriptionRateLimited(quint32 sourceId, quint16 topicId, quint32 requestedMillihz,
                                 quint32 effectiveMillihz);
    // SUBSCRIBE_RESULT came back with a non-SUCCESS status (section 1 codes).
    // Once per reason, not on every retry. A stale boot is staleBootReported().
    void subscriptionRejected(quint32 sourceId, quint16 topicId, quint8 status, quint16 errorCode);
    // The source restarted and this side holds its old boot_id. The answer to
    // a manifest request brings the new one, and onCatalogUpdated() then
    // subscribes again.
    void staleBootReported(quint32 sourceId);
    // A STATUS message was decoded (either version).
    void statusReceived();

private slots:
    void onControlFrameReceived(const traceview::BtpFrame& frame);

private:
    struct Subscriber {
        quint64 key = 0;
        quint32 rateMillihz = 0;
    };

    struct TopicState {
        quint32 sourceId = 0;
        quint16 topicId = 0;
        quint32 targetBootId = 0;      // boot this subscription was addressed to
        quint32 sentRateMillihz = 0;   // rate carried by the newest SUBSCRIBE sent
        quint32 inFlightSequence = 0;  // 0 = no SUBSCRIBE awaiting its result
        qint64 subscribeSentAtMs = 0;  // when inFlightSequence was sent, for the retry timeout
        quint32 subscriptionId = 0;
        quint32 effectiveRateMillihz = 0;
        quint32 grantedLeaseMs = 0;
        qint64 renewAtMs = 0;
        int rejections = 0;    // in a row, since the last grant or session
        qint64 retryAtMs = 0;  // rejected for a passing reason: when to ask again
        bool deferredForBootId = false;  // waiting on MANIFEST_DATA for target_boot_id
        quint8 lastStatus = 0;
        quint16 lastErrorCode = 0;
        // Last (requested, effective) pair notified, so renewals clamped the
        // same way do not re-notify. Zero once no longer limited.
        quint32 lastLimitNotifiedRequestedMillihz = 0;
        quint32 lastLimitNotifiedEffectiveMillihz = 0;
    };

    static quint64 makeKey(quint32 sourceId, quint16 topicId);

    quint32 desiredRateFor(quint64 key) const;
    int subscriberCountFor(quint64 key) const;
    // The shared endpoint counter for a hub channel, else m_nextSequence++.
    quint32 nextSequence();
    // Brings the wire state of `key` in line with its consumers: subscribes,
    // re-subscribes at a new rate, unsubscribes, or does nothing.
    void syncTopic(quint64 key);
    void sendSubscribe(TopicState& topic, quint32 rateMillihz);
    void sendUnsubscribe(const TopicState& topic);
    void sendControl(quint16 objectId, const QByteArray& payload, quint32 sequence);
    void handleSubscribeResult(const BtpFrame& frame);
    void handleUnsubscribeResult(const BtpFrame& frame);
    void handleStatus(const BtpFrame& frame);
    // Asks again for `sourceId`'s topics that wait in retryAtMs.
    void retryRejected(quint32 sourceId);
    // Erases `key` once it has no consumers, no grant and nothing in flight.
    void dropTopicIfIdle(quint64 key);

    BtpSession* m_session;
    TelemetryCatalog* m_catalog;
    // Nothing goes on the wire while down: a write on a dead link counts as a
    // transport error and restarts the recovery.
    bool m_sessionUp = false;

    quint32 m_clientSourceId;
    quint32 m_clientBootId;
    quint32 m_nextSequence = 1;
    quint64 m_nextHandle = 1;

    // Set by setEndpointIdentity(); 0 means the private, unsealed identity.
    quint32 m_endpointSourceId = 0;
    quint32 m_endpointBootId = 0;
    QByteArray m_endpointKey;
    std::function<quint32()> m_nextEndpointSequence;

    QHash<quint64, Subscriber> m_subscribers;       // handle -> consumer
    QHash<quint64, TopicState> m_topics;            // (source, topic) key -> wire state
    QHash<quint32, quint64> m_pendingSubscribes;    // request sequence -> topic key
    struct PendingUnsubscribe {
        quint64 key = 0;      // topic key
        qint64 sentAtMs = 0;  // for expiry when the UNSUBSCRIBE_RESULT is lost
    };
    QHash<quint32, PendingUnsubscribe> m_pendingUnsubscribes;  // request sequence -> pending

    StatusReport m_lastStatus;
    QHash<quint64, StatusTopicRecord> m_topicStatuses;

    QTimer m_leaseTimer;
};

}  // namespace traceview
