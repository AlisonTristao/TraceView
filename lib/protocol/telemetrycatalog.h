#pragma once

#include <QHash>
#include <QString>
#include <QVector>
#include <QtGlobal>
#include <QtMath>

#include <btp/telemetry.hpp>

namespace traceview {

// telemetry.md section 13's wire types. Identical octet values to
// btp::WireType (which pins them) -- kept as a client-side enum so schema and
// UI code read by name; the static_assert below keeps the two in step.
enum class TelemetryFieldType : quint8 {
    UInt8 = 0x01,
    UInt16 = 0x02,
    UInt32 = 0x03,
    UInt64 = 0x04,
    Int8 = 0x05,
    Int16 = 0x06,
    Int32 = 0x07,
    Int64 = 0x08,
    Float32 = 0x09,
    Float64 = 0x0A,
    Bool = 0x0B,
    Enum8 = 0x0C,
    Enum16 = 0x0D,
};

static_assert(quint8(TelemetryFieldType::UInt8) == quint8(btp::WireType::Uint8) &&
                  quint8(TelemetryFieldType::Float64) == quint8(btp::WireType::Float64) &&
                  quint8(TelemetryFieldType::Enum16) == quint8(btp::WireType::Enum16),
              "TelemetryFieldType must mirror btp::WireType");

// Width in bytes of one element of `type` (0 for an undefined type).
inline int telemetryFieldTypeWidth(TelemetryFieldType type) {
    return int(btp::wire_type_width(quint8(type)));
}

// telemetry.md section 4. PACKED_LE gives numeric fields, UTF8 a whole-topic
// text document, OPAQUE_BYTES whole-topic raw bytes for a consumer that knows
// the layout. The other encodings are declared but rejected.
enum class TelemetryEncoding : quint8 {
    Invalid = 0x00,
    OpaqueBytes = 0x01,
    Utf8 = 0x02,
    JsonUtf8 = 0x03,
    CsvUtf8 = 0x04,
    PackedLe = 0x05,
    TlvLe = 0x06,
};

// One structured field of a topic schema (telemetry.md section 3). Field
// identity is `fieldId`, never `order` or `name` -- see telemetry.md section
// 8 ("it never migrates by name or by position").
struct TelemetryFieldSchema {
    quint16 fieldId = 0;
    QString name;
    quint16 order = 0;
    TelemetryFieldType type = TelemetryFieldType::Float32;
    QString unit = QStringLiteral("1");
    double scale = 1.0;
    double offset = 0.0;
    quint16 elementCount = 1;     // 1 = scalar; >1 = fixed-size array
    quint16 maxElementCount = 0;  // set (with elementCount == 0) for a
                                  // variable-count array
    bool nullable = false;
    // The field's own declared operating range (manifest_format_version >= 3).
    // NaN in either means "not declared"; the BTP reader supplies that
    // sentinel for older manifests and fields without kFieldHasRange.
    double minValue = qQNaN();
    double maxValue = qQNaN();

    bool isVariableLength() const {
        return elementCount == 0 && maxElementCount > 0;
    }
};

// One (source_id, topic_id, schema_version) schema -- the full identity
// telemetry.md section 1 requires before decoding a sample's body.
struct TelemetryTopicSchema {
    quint32 sourceId = 0;
    quint16 topicId = 0;
    quint16 schemaVersion = 0;
    QString name;
    TelemetryEncoding encoding = TelemetryEncoding::PackedLe;
    QVector<TelemetryFieldSchema> fields;  // need not be pre-sorted by `order`;
                                           // orderedFieldSpecs() sorts a copy.

    const TelemetryFieldSchema* fieldById(quint16 fieldId) const;

    // `fields` sorted by `order`, as btp::SampleReader/Writer need. Cached
    // lazily; empty when `order` is not contiguous from zero (malformed).
    const QVector<btp::FieldSpec>& orderedFieldSpecs() const;

private:
    mutable QVector<btp::FieldSpec> m_orderedSpecs;
    mutable bool m_orderedSpecsBuilt = false;
};

// Source/topic/schema registry, free of UI types: widgets ask it what a field
// means instead of hardcoding offsets. Filled from the wire by ManifestClient.
class TelemetryCatalog {
public:
    // Last write wins for the same (sourceId, topicId, schemaVersion).
    void registerSchema(const TelemetryTopicSchema& schema);

    const TelemetryTopicSchema* lookup(quint32 sourceId, quint16 topicId,
                                       quint16 schemaVersion) const;

    // Every schema, unordered, for display only; decode uses lookup().
    QVector<TelemetryTopicSchema> allSchemas() const;

    // The source's current boot_id, which SUBSCRIBE needs as a non-zero
    // target_boot_id (commands.md section 4). Set by ManifestClient from each
    // MANIFEST_DATA's described_boot_id.
    void registerSourceBootId(quint32 sourceId, quint32 bootId);
    // Returns 0 if this source's boot_id is not known yet (no MANIFEST_DATA
    // applied for it in this process).
    quint32 sourceBootId(quint32 sourceId) const;

    void clear();

private:
    static quint64 makeKey(quint32 sourceId, quint16 topicId, quint16 schemaVersion);

    QHash<quint64, TelemetryTopicSchema> m_schemas;
    QHash<quint32, quint32> m_sourceBootIds;
};

// Test/tool fixture: registers bally_OS's protocol.test and robot.state
// schemas (schema_version 1, PACKED_LE) under `sourceId`. The app learns them
// from the robot's manifest instead.
void registerBallySoftwareCatalog(TelemetryCatalog& catalog, quint32 sourceId);

}  // namespace traceview
