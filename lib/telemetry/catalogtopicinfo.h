#pragma once

#include <QString>
#include <QVector>
#include <QtGlobal>
#include <QtMath>

namespace traceview {

// Display-only mirror of a TelemetryFieldSchema, so UI code needs no
// protocol dependency. `type`/`unit` are display strings.
struct CatalogTopicField {
    quint16 fieldId = 0;
    QString name;
    QString type;  // e.g. "float32", "uint8[4]"
    QString unit;
    // Declared operating range; NaN means not declared.
    double minValue = qQNaN();
    double maxValue = qQNaN();
};

// One (source_id, topic_id, schema_version) schema a device announced, for
// display without a protocol dependency. `name` is the topic's stable name.
struct CatalogTopicInfo {
    quint32 sourceId = 0;
    quint16 topicId = 0;
    quint16 schemaVersion = 0;
    QString name;
    QString encoding;  // e.g. "PACKED_LE"
    QVector<CatalogTopicField> fields;
};

}  // namespace traceview
