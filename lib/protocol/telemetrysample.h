#pragma once

#include <QByteArray>
#include <QtGlobal>

namespace traceview {

// One TELEMETRY logical message, validated and reassembled, with the 2-byte
// schema_version prefix (telemetry.md section 2) split out. `payload` is the
// still-opaque encoded_body; TelemetryCatalog decodes it.
//
// source_id/boot_id/sequence/timestamp_us come from the origin and must not
// be rewritten by any hop (model.md sections 3-4) -- never substitute local
// arrival time for timestampUs.
struct TelemetrySample {
    quint32 sourceId = 0;
    quint32 bootId = 0;
    quint32 sequence = 0;
    quint64 timestampUs = 0;
    quint16 topicId = 0;  // envelope object_id, see telemetry.md section 1
    quint16 schemaVersion = 0;
    // Wire fragments this message was reassembled from, for diagnostics only:
    // btp::Receiver normalizes the header itself to fragment_count=1.
    quint8 fragmentCount = 1;
    QByteArray payload;  // encoded_body: opaque, never assumed to be UTF-8
};

}  // namespace traceview
