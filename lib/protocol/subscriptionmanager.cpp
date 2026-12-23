#include "protocol/subscriptionmanager.h"

#include <QDateTime>
#include <QRandomGenerator>
#include <btp/codec.hpp>
#include <btp/messages.hpp>

#include <cstdint>

#include "protocol/btpframe.h"
#include "protocol/btpsession.h"
#include "protocol/channelseal.h"
#include "protocol/protocolrouter.h"
#include "protocol/telemetrycatalog.h"

namespace traceview {

namespace {

constexpr quint16 kControlSubscribe = 0x0005;
constexpr quint16 kControlSubscribeResult = 0x0006;
constexpr quint16 kControlUnsubscribe = 0x0007;
constexpr quint16 kControlUnsubscribeResult = 0x0008;
constexpr quint16 kControlStatus = 0x0009;
constexpr quint8 kStatusSuccess = 0x00;

constexpr int kSubscribeResultSize = 28;    // 12 ref + 1 + 1 + 2 + 4 + 4 + 4
constexpr int kUnsubscribeResultSize = 16;  // 12 ref + 1 + 1 + 2

// Renew at half the granted lease, leaving margin for a lost round trip
// (commands.md section 4).
constexpr quint32 kMinRenewIntervalMs = 500;
constexpr int kLeaseTimerIntervalMs = 1000;

// A SUBSCRIBE with no reply by then is retried; otherwise one lost frame
// (common over ESP-NOW near running motors) would leave the topic pending
// forever. Short enough for several retries within the second half of the
// lease, well above any real round trip.
constexpr qint64 kSubscribePendingTimeoutMs = 1500;

// After this, a missing UNSUBSCRIBE_RESULT's bookkeeping entry is forgotten
// (local state was released when the request went out).
constexpr qint64 kUnsubscribePendingTimeoutMs = 10000;

// Wait before a SUBSCRIBE the source had no room for is sent again: doubles on
// each rejection, up to the ceiling.
constexpr qint64 kRejectedRetryMs = 5000;
constexpr qint64 kMaxRejectedRetryMs = 60000;

// Whether the same request can succeed later. The rest (no such topic, not
// authorized, malformed) is the source's final answer.
bool isPassing(quint8 status, quint16 errorCode) {
    if (status == quint8(btp::ResultStatus::Busy) ||
        status == quint8(btp::ResultStatus::Timeout)) {
        return true;
    }
    switch (static_cast<btp::ResultError>(errorCode)) {
        case btp::ResultError::CapacityExhausted:
        case btp::ResultError::ExecutionTimeout:
        case btp::ResultError::InternalError:
        case btp::ResultError::RequestConflict:
        case btp::ResultError::StaleTargetBoot:
            return true;
        default:
            return false;
    }
}

// A ByteView over a QByteArray, for the btp::messages decoders.
const std::uint8_t* asBytes(const QByteArray& data) {
    return reinterpret_cast<const std::uint8_t*>(data.constData());
}

qint64 renewIntervalFor(quint32 grantedLeaseMs) {
    return qint64(qMax(grantedLeaseMs / 2, kMinRenewIntervalMs));
}

}  // namespace

quint32 SubscriptionManager::nextSequence() {
    return m_nextEndpointSequence ? m_nextEndpointSequence() : m_nextSequence++;
}

SubscriptionManager::SubscriptionManager(BtpSession* session, ProtocolRouter* router,
                                         TelemetryCatalog* catalog, QObject* parent)
    : QObject(parent), m_session(session), m_catalog(catalog) {
    connect(router, &ProtocolRouter::controlFrameReceived, this,
            &SubscriptionManager::onControlFrameReceived);

    // Private request identity: SUBSCRIBE_RESULT echoes (source_id, boot_id,
    // sequence) back (commands.md section 1), so it need not match HELLO's.
    m_clientSourceId = QRandomGenerator::global()->generate() | 1u;
    m_clientBootId = QRandomGenerator::global()->generate() | 1u;

    m_leaseTimer.setInterval(kLeaseTimerIntervalMs);
    connect(&m_leaseTimer, &QTimer::timeout, this,
            [this] { renewDueSubscriptions(QDateTime::currentMSecsSinceEpoch()); });
    m_leaseTimer.start();
}

quint64 SubscriptionManager::makeKey(quint32 sourceId, quint16 topicId) {
    return (quint64(sourceId) << 16) | quint64(topicId);
}

quint32 SubscriptionManager::desiredRateFor(quint64 key) const {
    quint32 highest = 0;
    for (const Subscriber& subscriber : m_subscribers) {
        if (subscriber.key == key) {
            highest = qMax(highest, subscriber.rateMillihz);
        }
    }
    return highest;
}

int SubscriptionManager::subscriberCountFor(quint64 key) const {
    int count = 0;
    for (const Subscriber& subscriber : m_subscribers) {
        if (subscriber.key == key) {
            ++count;
        }
    }
    return count;
}

quint64 SubscriptionManager::addSubscriber(quint32 sourceId, quint16 topicId,
                                           quint32 requestedRateMillihz) {
    if (sourceId == 0 || topicId == 0 || requestedRateMillihz == 0) {
        return 0;  // an unconfigured widget must not put anything on the wire
    }

    const quint64 key = makeKey(sourceId, topicId);
    const quint64 handle = m_nextHandle++;
    m_subscribers.insert(handle, Subscriber{key, requestedRateMillihz});

    if (!m_topics.contains(key)) {
        TopicState topic;
        topic.sourceId = sourceId;
        topic.topicId = topicId;
        m_topics.insert(key, topic);
    }
    syncTopic(key);
    return handle;
}

quint64 SubscriptionManager::updateSubscriber(quint64 handle, quint32 sourceId, quint16 topicId,
                                              quint32 requestedRateMillihz) {
    const auto it = m_subscribers.constFind(handle);
    if (it != m_subscribers.constEnd() && it.value().key == makeKey(sourceId, topicId) &&
        it.value().rateMillihz == requestedRateMillihz) {
        return handle;  // unchanged binding: no churn on the wire
    }
    removeSubscriber(handle);
    return addSubscriber(sourceId, topicId, requestedRateMillihz);
}

void SubscriptionManager::removeSubscriber(quint64 handle) {
    const auto it = m_subscribers.constFind(handle);
    if (it == m_subscribers.constEnd()) {
        return;
    }
    const quint64 key = it.value().key;
    m_subscribers.erase(it);
    syncTopic(key);
}

void SubscriptionManager::syncTopic(quint64 key) {
    const auto it = m_topics.find(key);
    if (it == m_topics.end()) {
        return;
    }
    TopicState& topic = it.value();
    const quint32 desired = desiredRateFor(key);

    if (desired == 0) {
        // Last consumer gone: the only place an UNSUBSCRIBE is sent.
        topic.deferredForBootId = false;
        if (topic.subscriptionId != 0) {
            sendUnsubscribe(topic);
            topic.subscriptionId = 0;
            topic.effectiveRateMillihz = 0;
            topic.grantedLeaseMs = 0;
            topic.sentRateMillihz = 0;
            topic.renewAtMs = 0;
        }
        // If a SUBSCRIBE is still in flight there is no subscription_id to
        // unsubscribe yet; handleSubscribeResult() releases the grant the
        // moment it arrives.
        dropTopicIfIdle(key);
        emit subscriptionsChanged();
        return;
    }

    const bool noGrantYet = topic.subscriptionId == 0 && topic.inFlightSequence == 0;
    if (desired != topic.sentRateMillihz || noGrantYet) {
        sendSubscribe(topic, desired);
    }
    emit subscriptionsChanged();
}

void SubscriptionManager::sendSubscribe(TopicState& topic, quint32 rateMillihz) {
    if (!m_sessionUp) {
        return;  // onSessionEstablished() subscribes every live consumer
    }
    // target_boot_id must be non-zero and only MANIFEST_DATA tells the boot:
    // hold the request until then (onCatalogUpdated() retries).
    const quint32 bootId = m_catalog ? m_catalog->sourceBootId(topic.sourceId) : 0;
    if (bootId == 0) {
        topic.deferredForBootId = true;
        return;
    }

    btp::Subscribe request{};
    request.target_source_id = topic.sourceId;
    request.target_boot_id = bootId;
    request.topic_id = topic.topicId;
    request.requested_rate_millihz = rateMillihz;
    request.requested_lease_ms = kRequestedLeaseMs;

    std::uint8_t buffer[32];
    std::size_t written = 0;
    if (btp::encode_subscribe(request, buffer, sizeof(buffer), &written) != btp::MessageError::Ok) {
        return;  // a zero field (unknown topic / zero rate): nothing to send
    }
    const QByteArray payload(reinterpret_cast<const char*>(buffer), static_cast<int>(written));

    const quint32 sequence = nextSequence();
    sendControl(kControlSubscribe, payload, sequence);

    topic.targetBootId = bootId;
    topic.sentRateMillihz = rateMillihz;
    topic.inFlightSequence = sequence;
    topic.subscribeSentAtMs = QDateTime::currentMSecsSinceEpoch();
    topic.deferredForBootId = false;
    topic.retryAtMs = 0;
    m_pendingSubscribes.insert(sequence, makeKey(topic.sourceId, topic.topicId));
}

void SubscriptionManager::sendUnsubscribe(const TopicState& topic) {
    btp::Unsubscribe request{};
    request.target_source_id = topic.sourceId;
    request.target_boot_id = topic.targetBootId;
    request.subscription_id = topic.subscriptionId;

    std::uint8_t buffer[16];
    std::size_t written = 0;
    if (btp::encode_unsubscribe(request, buffer, sizeof(buffer), &written) != btp::MessageError::Ok) {
        return;
    }
    const QByteArray payload(reinterpret_cast<const char*>(buffer), static_cast<int>(written));

    const quint32 sequence = nextSequence();
    sendControl(kControlUnsubscribe, payload, sequence);
    m_pendingUnsubscribes.insert(
        sequence, {makeKey(topic.sourceId, topic.topicId), QDateTime::currentMSecsSinceEpoch()});
}

void SubscriptionManager::sendControl(quint16 objectId, const QByteArray& payload,
                                      quint32 sequence) {
    const bool isEndpoint = m_endpointSourceId != 0;

    btp::Header header{};
    header.type = btp::MessageType::Control;
    header.flags = 0;
    header.source_id = isEndpoint ? m_endpointSourceId : m_clientSourceId;
    header.boot_id = isEndpoint ? m_endpointBootId : m_clientBootId;
    header.sequence = sequence;
    header.timestamp_us = static_cast<quint64>(QDateTime::currentMSecsSinceEpoch()) * 1000ULL;
    header.object_id = objectId;
    header.fragment_index = 0;
    header.fragment_count = 1;

    QByteArray outPayload = payload;
    if (isEndpoint) {
        // Channel B to a robot: never send in the clear without a key.
        if (m_endpointKey.isEmpty()) {
            return;
        }
        outPayload = ChannelSeal::seal(m_endpointKey, header, payload);
        if (outPayload.isEmpty()) {
            return;
        }
    }

    btp::Frame frame{};
    frame.header = header;
    frame.payload.data = reinterpret_cast<const std::uint8_t*>(outPayload.constData());
    frame.payload.size = static_cast<std::size_t>(outPayload.size());
    m_session->sendFrame(frame);
}

void SubscriptionManager::setEndpointIdentity(quint32 selfSourceId, quint32 selfBootId,
                                              const QByteArray& endpointKey,
                                              std::function<quint32()> nextSequenceFn) {
    m_endpointSourceId = selfSourceId;
    m_endpointBootId = selfBootId;
    m_endpointKey = endpointKey;
    m_nextEndpointSequence = std::move(nextSequenceFn);
}

void SubscriptionManager::onControlFrameReceived(const BtpFrame& frame) {
    switch (frame.objectId) {
        case kControlSubscribeResult:
            handleSubscribeResult(frame);
            break;
        case kControlUnsubscribeResult:
            handleUnsubscribeResult(frame);
            break;
        case kControlStatus:
            handleStatus(frame);
            break;
        default:
            break;
    }
}

void SubscriptionManager::handleSubscribeResult(const BtpFrame& frame) {
    // The 28-octet SUBSCRIBE_RESULT layout (commands.md section 4) is
    // btp::decode_subscribe_result.
    btp::SubscribeResult result{};
    if (btp::decode_subscribe_result(asBytes(frame.payload),
                                     static_cast<std::size_t>(frame.payload.size()),
                                     &result) != btp::MessageError::Ok) {
        return;
    }
    // Correlate on the full (source, boot, sequence) triple (commands.md
    // section 1), under whichever identity sendControl() used.
    const quint32 expectedSourceId = m_endpointSourceId != 0 ? m_endpointSourceId : m_clientSourceId;
    const quint32 expectedBootId = m_endpointSourceId != 0 ? m_endpointBootId : m_clientBootId;
    if (result.request.request_source_id != expectedSourceId ||
        result.request.request_boot_id != expectedBootId) {
        return;
    }
    const quint32 replyToSequence = result.request.reply_to_sequence;
    const auto pending = m_pendingSubscribes.find(replyToSequence);
    if (pending == m_pendingSubscribes.end()) {
        return;
    }
    const quint64 key = pending.value();
    m_pendingSubscribes.erase(pending);

    const auto it = m_topics.find(key);
    if (it == m_topics.end()) {
        return;
    }
    TopicState& topic = it.value();
    if (topic.inFlightSequence != replyToSequence) {
        return;  // superseded by a newer SUBSCRIBE for the same topic
    }
    topic.inFlightSequence = 0;

    const quint8 status = result.status;
    const quint16 errorCode = result.error_code;
    const quint32 subscriptionId = result.subscription_id;
    const quint32 effectiveRate = result.effective_rate_millihz;
    const quint32 grantedLease = result.granted_lease_ms;

    const bool sameAnswer = topic.rejections > 0 && topic.lastStatus == status &&
                            topic.lastErrorCode == errorCode;
    topic.lastStatus = status;
    topic.lastErrorCode = errorCode;

    if (status == kStatusSuccess && subscriptionId != 0) {
        topic.rejections = 0;
        const quint32 requested = topic.sentRateMillihz;
        topic.subscriptionId = subscriptionId;
        topic.effectiveRateMillihz = effectiveRate;
        topic.grantedLeaseMs = grantedLease;
        topic.renewAtMs = QDateTime::currentMSecsSinceEpoch() + renewIntervalFor(grantedLease);
        if (effectiveRate != 0 && effectiveRate < requested) {
            // Clamped to the schema maximum; the UI shows effectiveRateMillihz.
            // Notify only for a new pair, not on every renewal.
            if (requested != topic.lastLimitNotifiedRequestedMillihz ||
                effectiveRate != topic.lastLimitNotifiedEffectiveMillihz) {
                topic.lastLimitNotifiedRequestedMillihz = requested;
                topic.lastLimitNotifiedEffectiveMillihz = effectiveRate;
                emit subscriptionRateLimited(topic.sourceId, topic.topicId, requested,
                                             effectiveRate);
            }
        } else {
            topic.lastLimitNotifiedRequestedMillihz = 0;
            topic.lastLimitNotifiedEffectiveMillihz = 0;
        }
    } else {
        topic.subscriptionId = 0;
        topic.effectiveRateMillihz = 0;
        topic.grantedLeaseMs = 0;
        topic.renewAtMs = 0;
        // Forget the request so a later change retries it.
        topic.sentRateMillihz = 0;
        const quint32 sourceId = topic.sourceId;
        const quint16 topicId = topic.topicId;
        ++topic.rejections;
        if (isPassing(status, errorCode)) {
            const int doublings = qMin(topic.rejections - 1, 10);
            topic.retryAtMs = QDateTime::currentMSecsSinceEpoch() +
                              qMin(kRejectedRetryMs << doublings, kMaxRejectedRetryMs);
        }
        if (errorCode == quint16(btp::ResultError::StaleTargetBoot)) {
            emit staleBootReported(sourceId);
        } else if (!sameAnswer) {
            emit subscriptionRejected(sourceId, topicId, status, errorCode);
        }
        // `topic` may be gone: a listener can add or remove consumers.
        dropTopicIfIdle(key);
        emit subscriptionsChanged();
        return;
    }

    // Reconcile with whatever happened to the consumers while the request was
    // in flight (a widget closed, or another one asked for a higher rate).
    const quint32 desired = desiredRateFor(key);
    if (desired == 0) {
        if (topic.subscriptionId != 0) {
            sendUnsubscribe(topic);
            topic.subscriptionId = 0;
            topic.effectiveRateMillihz = 0;
            topic.sentRateMillihz = 0;
            topic.renewAtMs = 0;
        }
        dropTopicIfIdle(key);
    } else if (topic.subscriptionId != 0 && desired != topic.sentRateMillihz) {
        sendSubscribe(topic, desired);
    }
    emit subscriptionsChanged();
}

void SubscriptionManager::handleUnsubscribeResult(const BtpFrame& frame) {
    // Only the request reference matters: removing an absent subscription is
    // SUCCESS anyway.
    btp::ControlResult result{};
    if (btp::decode_unsubscribe_result(asBytes(frame.payload),
                                       static_cast<std::size_t>(frame.payload.size()),
                                       &result) != btp::MessageError::Ok) {
        return;
    }
    const quint32 expectedSourceId = m_endpointSourceId != 0 ? m_endpointSourceId : m_clientSourceId;
    const quint32 expectedBootId = m_endpointSourceId != 0 ? m_endpointBootId : m_clientBootId;
    if (result.request.request_source_id != expectedSourceId ||
        result.request.request_boot_id != expectedBootId) {
        return;
    }
    const quint32 replyToSequence = result.request.reply_to_sequence;
    const auto pending = m_pendingUnsubscribes.find(replyToSequence);
    if (pending == m_pendingUnsubscribes.end()) {
        return;
    }
    const quint64 key = pending.value().key;
    m_pendingUnsubscribes.erase(pending);
    // Local state was released on send; this only drops the topic entry.
    dropTopicIfIdle(key);
    retryRejected(static_cast<quint32>(key >> 16));
    emit subscriptionsChanged();
}

void SubscriptionManager::handleStatus(const BtpFrame& frame) {
    StatusReport report;
    if (!parseStatusPayload(frame.payload, &report)) {
        return;
    }
    m_lastStatus = report;
    if (report.statusVersion >= 2) {
        // v2 is a full snapshot and replaces the map; v1 has no topics and
        // leaves it untouched.
        m_topicStatuses.clear();
        for (const StatusTopicRecord& record : report.topics) {
            m_topicStatuses.insert(makeKey(record.sourceId, record.topicId), record);
        }
    }
    emit statusReceived();
}

void SubscriptionManager::dropTopicIfIdle(quint64 key) {
    const auto it = m_topics.find(key);
    if (it == m_topics.end()) {
        return;
    }
    const TopicState& topic = it.value();
    if (topic.inFlightSequence != 0 || topic.subscriptionId != 0 || subscriberCountFor(key) > 0) {
        return;
    }
    m_topics.erase(it);
}

QVector<TopicSubscriptionState> SubscriptionManager::subscriptions() const {
    QVector<TopicSubscriptionState> result;
    result.reserve(m_topics.size());
    for (auto it = m_topics.constBegin(); it != m_topics.constEnd(); ++it) {
        const TopicState& topic = it.value();
        TopicSubscriptionState state;
        state.sourceId = topic.sourceId;
        state.topicId = topic.topicId;
        state.subscriberCount = subscriberCountFor(it.key());
        state.requestedRateMillihz = desiredRateFor(it.key());
        state.effectiveRateMillihz = topic.effectiveRateMillihz;
        state.grantedLeaseMs = topic.grantedLeaseMs;
        state.subscriptionId = topic.subscriptionId;
        state.lastStatus = topic.lastStatus;
        state.lastErrorCode = topic.lastErrorCode;
        state.awaitingResult = topic.inFlightSequence != 0;
        result.append(state);
    }
    return result;
}

QVector<StatusTopicRecord> SubscriptionManager::topicStatuses() const {
    QVector<StatusTopicRecord> result;
    result.reserve(m_topicStatuses.size());
    for (const StatusTopicRecord& record : m_topicStatuses) {
        result.append(record);
    }
    return result;
}

void SubscriptionManager::renewDueSubscriptions(qint64 nowMs) {
    for (auto it = m_pendingUnsubscribes.begin(); it != m_pendingUnsubscribes.end();) {
        if (nowMs - it.value().sentAtMs >= kUnsubscribePendingTimeoutMs) {
            const quint64 key = it.value().key;
            it = m_pendingUnsubscribes.erase(it);
            dropTopicIfIdle(key);
        } else {
            ++it;
        }
    }

    const QList<quint64> keys = m_topics.keys();
    for (quint64 key : keys) {
        const auto it = m_topics.find(key);
        if (it == m_topics.end()) {
            continue;
        }
        TopicState& topic = it.value();

        if (topic.inFlightSequence != 0) {
            if (nowMs - topic.subscribeSentAtMs < kSubscribePendingTimeoutMs) {
                continue;  // still within the round-trip's normal budget
            }
            // Drop the stale sequence and retry. Safe either way: the source
            // treats a repeated SUBSCRIBE as a renewal of the same slot.
            m_pendingSubscribes.remove(topic.inFlightSequence);
            topic.inFlightSequence = 0;
            const quint32 desired = desiredRateFor(key);
            if (desired != 0) {
                sendSubscribe(topic, desired);
            } else {
                dropTopicIfIdle(key);
            }
            emit subscriptionsChanged();
            continue;
        }

        const qint64 dueAtMs = topic.subscriptionId != 0 ? topic.renewAtMs : topic.retryAtMs;
        if (dueAtMs == 0 || nowMs < dueAtMs) {
            continue;
        }
        const quint32 desired = desiredRateFor(key);
        if (desired == 0) {
            continue;  // no consumer left; syncTopic() already unsubscribed
        }
        // Rejected for a passing reason: ask again. Granted: a new sequence
        // with the same bytes renews (re-creates atomically) the same
        // session's subscription for this topic -- section 4.
        sendSubscribe(topic, desired);
    }
}

void SubscriptionManager::retryRejected(quint32 sourceId) {
    const QList<quint64> keys = m_topics.keys();
    for (const quint64 key : keys) {
        const auto it = m_topics.find(key);
        if (it == m_topics.end() || it.value().sourceId != sourceId || it.value().retryAtMs == 0) {
            continue;
        }
        const quint32 desired = desiredRateFor(key);
        if (desired != 0) {
            sendSubscribe(it.value(), desired);
        }
    }
}

void SubscriptionManager::onSessionEstablished() {
    m_sessionUp = true;
    // Grants belonged to the old session: drop them and re-subscribe below.
    m_pendingSubscribes.clear();
    m_pendingUnsubscribes.clear();
    for (auto it = m_topics.begin(); it != m_topics.end(); ++it) {
        TopicState& topic = it.value();
        topic.subscriptionId = 0;
        topic.effectiveRateMillihz = 0;
        topic.grantedLeaseMs = 0;
        topic.sentRateMillihz = 0;
        topic.inFlightSequence = 0;
        topic.renewAtMs = 0;
        topic.retryAtMs = 0;
        topic.rejections = 0;
        topic.deferredForBootId = false;
    }
    const QList<quint64> keys = m_topics.keys();
    for (quint64 key : keys) {
        syncTopic(key);
    }
    emit subscriptionsChanged();
}

void SubscriptionManager::onSessionLost() {
    m_sessionUp = false;
    m_pendingSubscribes.clear();
    m_pendingUnsubscribes.clear();
    const QList<quint64> keys = m_topics.keys();
    for (quint64 key : keys) {
        const auto it = m_topics.find(key);
        if (it == m_topics.end()) {
            continue;
        }
        TopicState& topic = it.value();
        topic.subscriptionId = 0;
        topic.effectiveRateMillihz = 0;
        topic.grantedLeaseMs = 0;
        topic.sentRateMillihz = 0;
        topic.inFlightSequence = 0;
        topic.renewAtMs = 0;
        topic.retryAtMs = 0;
        topic.rejections = 0;
        topic.deferredForBootId = false;
        // Consumers stay registered: they are widgets that are still open.
        dropTopicIfIdle(key);
    }
    emit subscriptionsChanged();
}

void SubscriptionManager::onPeerRebooted(quint32 sourceId) {
    if (sourceId == 0) {
        return;
    }

    QList<quint64> affected;
    for (auto it = m_topics.begin(); it != m_topics.end(); ++it) {
        if (it.value().sourceId != sourceId) {
            continue;
        }
        TopicState& topic = it.value();
        topic.subscriptionId = 0;
        topic.effectiveRateMillihz = 0;
        topic.grantedLeaseMs = 0;
        topic.sentRateMillihz = 0;
        topic.inFlightSequence = 0;
        topic.renewAtMs = 0;
        topic.targetBootId = 0;
        topic.retryAtMs = 0;
        topic.rejections = 0;
        topic.deferredForBootId = false;
        affected.append(it.key());
    }
    if (affected.isEmpty()) {
        return;
    }

    // In-flight requests addressed the old boot: forget them so a late reply
    // is not taken for the new request's.
    for (const quint32 seq : m_pendingSubscribes.keys()) {
        if (affected.contains(m_pendingSubscribes.value(seq))) {
            m_pendingSubscribes.remove(seq);
        }
    }
    for (const quint32 seq : m_pendingUnsubscribes.keys()) {
        if (affected.contains(m_pendingUnsubscribes.value(seq).key)) {
            m_pendingUnsubscribes.remove(seq);
        }
    }

    for (const quint64 key : affected) {
        syncTopic(key);  // re-SUBSCRIBE against the new boot (from the catalog)
    }
    emit subscriptionsChanged();
}

void SubscriptionManager::onPeerReconnected(quint32 sourceId) {
    if (sourceId == 0) {
        return;
    }

    QList<quint64> affected;
    for (auto it = m_topics.begin(); it != m_topics.end(); ++it) {
        if (it.value().sourceId != sourceId || subscriberCountFor(it.key()) == 0) {
            continue;
        }
        // A reply to a request from before the outage no longer counts.
        it.value().inFlightSequence = 0;
        affected.append(it.key());
    }

    if (affected.isEmpty()) {
        return;
    }

    for (const quint32 sequence : m_pendingSubscribes.keys()) {
        if (affected.contains(m_pendingSubscribes.value(sequence))) {
            m_pendingSubscribes.remove(sequence);
        }
    }
    for (const quint64 key : affected) {
        auto it = m_topics.find(key);
        if (it == m_topics.end()) {
            continue;
        }
        const quint32 desired = desiredRateFor(key);
        if (desired != 0) {
            sendSubscribe(it.value(), desired);
        }
    }
    emit subscriptionsChanged();
}

void SubscriptionManager::onCatalogUpdated() {
    const QList<quint64> keys = m_topics.keys();
    for (quint64 key : keys) {
        const auto it = m_topics.constFind(key);
        if (it == m_topics.constEnd()) {
            continue;
        }
        // Rejected by the previous boot: the new one may answer differently.
        const TopicState& topic = it.value();
        const bool newBoot = topic.rejections > 0 && topic.inFlightSequence == 0 && m_catalog &&
                             m_catalog->sourceBootId(topic.sourceId) != topic.targetBootId;
        if (topic.deferredForBootId || newBoot) {
            syncTopic(key);
        }
    }
}

}  // namespace traceview
