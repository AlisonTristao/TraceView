#pragma once

#include <QHash>
#include <QSet>
#include <QString>
#include <QtGlobal>

#include "telemetry/telemetrybinding.h"
#include "telemetry/telemetryseriesbuffer.h"

namespace traceview {

// One plotted field of one device. No elementIndex: widgets filter by
// fieldId alone.
struct TelemetryHistoryKey {
    QString deviceId;
    quint32 sourceId = 0;
    quint16 topicId = 0;
    quint16 fieldId = 0;

    bool operator==(const TelemetryHistoryKey& other) const {
        return deviceId == other.deviceId && sourceId == other.sourceId &&
               topicId == other.topicId && fieldId == other.fieldId;
    }
};

inline size_t qHash(const TelemetryHistoryKey& key, size_t seed = 0) {
    return qHashMulti(seed, key.deviceId, key.sourceId, key.topicId, key.fieldId);
}

// Recent samples of every field any workspace plots, so a widget rebuilt by
// a workspace switch seeds itself with what arrived while it was hidden.
// Only keys in setRetention() are kept, each at its capacity; everything
// else costs one hash lookup. Pure data.
class TelemetryHistory {
public:
    // Replaces the recorded keys: absent ones are dropped, kept ones resized
    // (oldest trimmed), new ones start empty. Capacity at least 1.
    void setRetention(const QHash<TelemetryHistoryKey, int>& capacities);

    // Records one decoded sample for `deviceId`, if its field is retained.
    void append(const QString& deviceId, const TelemetryFieldBinding& binding,
                quint64 timestampUs, double value);

    // nullptr when `key` is not retained.
    const TelemetrySeriesBuffer* buffer(const TelemetryHistoryKey& key) const;

    // Empties `key`'s samples but keeps recording it. A no-op when `key` is
    // not retained.
    void clear(const TelemetryHistoryKey& key);

private:
    QHash<TelemetryHistoryKey, TelemetrySeriesBuffer> m_buffers;
    // (sourceId, topicId, fieldId) of every retained key, any device:
    // append() runs for every sample of every device, and most are not
    // retained -- this integer check rejects them before the QString hash.
    QSet<quint64> m_retainedFields;
    static quint64 fieldKey(quint32 sourceId, quint16 topicId, quint16 fieldId) {
        return (quint64(sourceId) << 32) | (quint64(topicId) << 16) | quint64(fieldId);
    }
};

}  // namespace traceview
