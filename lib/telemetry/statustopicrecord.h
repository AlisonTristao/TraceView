#pragma once

#include <QtGlobal>

namespace traceview {

// Per-topic metrics. A topic is the (sourceId, topicId) pair: one connection
// can carry several sources.
struct StatusTopicRecord {
    quint32 sourceId = 0;
    quint16 topicId = 0;
    quint16 subscriberCount = 0;
    quint32 effectiveRateMillihz = 0;  // zero: not being published right now
    quint64 bytesTotal = 0;            // logical payload octets, monotonic since the source's boot
    quint64 samplesDroppedTotal = 0;   // monotonic since the source's boot
};

}  // namespace traceview
