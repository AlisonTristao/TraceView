#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QVector>
#include <QtGlobal>
#include <functional>
#include <utility>

#include "telemetry/deviceinforecord.h"

namespace btp {
class Node;
struct ManifestHeader;
struct NodeManifest;
struct NodeManifestOutcome;
}  // namespace btp

namespace traceview {

class TelemetryCatalog;
struct TelemetryTopicSchema;

// Turns MANIFEST_DATA into the TelemetryCatalog everything downstream decodes
// against (BTP docs/commands.md section 3).
//
// The wire half is btp::Node's: requests go through
// Node::request_manifest[_cached]() and every SUCCESS comes back through
// Node::on_manifest(), which this class implements. The Node also runs the
// manifest cache (backed by ManifestStore), so a NOT_MODIFIED arrives here
// already paired with the cached topics.
//
// This class parses topic/field records into TelemetryTopicSchema, tracks
// each source's revision and boot, rate-limits unknown-schema re-requests and
// emits the Qt signals. Each MANIFEST_DATA describes one whole source and is
// applied as it arrives, replacing what was known of that source.
class ManifestClient : public QObject {
    Q_OBJECT

public:
    // Installs itself as `node`'s on_manifest() callback; `node` must outlive
    // this object.
    ManifestClient(btp::Node& node, TelemetryCatalog* catalog, QObject* parent = nullptr);
    ~ManifestClient() override;

public slots:
    // Console session (serial/USB to a dongle): enumerate (target 0), unless
    // this same dongle's catalog already arrived in this process and
    // HELLO_RESULT announces the revision it had then.
    void onSessionEstablished(quint32 peerSourceId, quint32 peerConfigRevision);

    // Direct session (TCP, BLE or a robot's own serial port): asks the robot
    // for its catalog, with the cached revision.
    void onDirectSessionEstablished(quint32 peerSourceId);

    // While catalogOutstanding(): the request again, on every call at first
    // and then on one in a few, for a peer that never answers it.
    void retryOutstandingCatalog();

    // Asks one source for its catalog, with the cached revision if any (an
    // unchanged source answers a ~60-byte NOT_MODIFIED). Zero, the
    // enumeration wildcard, is refused.
    void requestCatalogFor(quint32 sourceId);

    // A full target=0 enumeration, unconditionally. Never uses the cache --
    // known_config_revision names one source's revision.
    void requestFullCatalog();

    // From TelemetryFieldRouter::unknownSchema: re-requests that source's
    // manifest, rate-limited per source.
    void onUnknownSchema(quint32 sourceId, quint16 topicId, quint16 schemaVersion);

public:
    // Asked before a manifest is applied; false drops it. Unset: all apply.
    using AcceptFn = std::function<bool(const btp::ManifestHeader& header)>;
    void setAcceptFilter(AcceptFn accept) {
        m_accept = std::move(accept);
    }

    // The current session's peer has not described itself yet: the request or
    // the answer was lost, whatever an earlier session left in the catalog.
    bool catalogOutstanding() const {
        return m_awaitedSource != 0;
    }

    // The backend now talks to another device: nothing the old one described
    // applies any more.
    void forgetCatalog();

    // NodeRx::ManifestRejected: clears that target's cooldown so a later
    // retry is not blocked.
    void onManifestRejected(const btp::NodeManifestOutcome& outcome);

    // Registers the cached schemas for `sourceId` (no boot_id, so SUBSCRIBE
    // still waits for a live answer), so the widget editors list its topics
    // before it connects. Returns whether anything was registered.
    bool primeFromCache(quint32 sourceId);

    // The cached manifest of `sourceId`, parsed but not registered, for UI
    // shown while it is offline. False when there is no usable entry.
    static bool readCached(quint32 sourceId, QVector<TelemetryTopicSchema>* topics,
                           QVector<DeviceInfoRecord>* info);

    // The cached source whose source_info "name" is `name` (case-insensitive),
    // or 0 if none or several match. How an offline direct device finds its
    // cache entry before HELLO_RESULT gives its source_id.
    static quint32 cachedSourceNamed(const QString& name);

    // One delivered manifest, exactly as Node::on_manifest() hands it over.
    // Public so a test can drive the parse side without a wire.
    void applyManifest(const btp::NodeManifest& manifest);

signals:
    // A SUCCESS was applied (schemas and/or boot_id, NOT_MODIFIED included).
    // SubscriptionManager then sends SUBSCRIBEs held back for lack of a boot.
    void catalogUpdated();

    // Every applied SUCCESS for one source. A hub child has no HELLO_RESULT,
    // so its card's reported identity comes from here.
    void sourceDescribed(quint32 sourceId, quint32 bootId, quint32 configRevision);

    // A NOT_MODIFIED carried another name or source_info than the cached
    // manifest: `payload` is that one brought up to date, to be stored. The
    // topics are the cached ones.
    void cachedManifestOutdated(quint32 sourceId, const QByteArray& payload);

    // The source_info block (commands.md 3.12) of a SUCCESS for `sourceId`,
    // when it carried entries. Rides NOT_MODIFIED too (not covered by
    // config_revision).
    void sourceInfoReported(quint32 sourceId, const QVector<traceview::DeviceInfoRecord>& info);

private:
    btp::Node& m_node;
    AcceptFn m_accept;
    TelemetryCatalog* m_catalog;

    void expectCatalog(quint32 peerSourceId, quint32 peerConfigRevision, bool enumerate);

    // The peer of the current session, until its own manifest is applied.
    quint32 m_awaitedSource = 0;
    quint32 m_awaitedRevision = 0;  // as HELLO_RESULT announced it
    bool m_awaitedByEnumeration = false;
    int m_awaitedRetries = 0;
    // The last peer whose manifest was applied, and its announced revision.
    quint32 m_confirmedSource = 0;
    quint32 m_confirmedRevision = 0;

    QHash<quint32, qint64>
        m_lastRequestMsBySource;  // sourceId -> time of the last unknown-schema request
};

}  // namespace traceview
