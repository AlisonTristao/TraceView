#pragma once

#include <QMetaType>
#include <QtGlobal>

namespace traceview {

// One plottable value: (sourceId, topicId, fieldId, elementIndex), opaque
// integers the Backend assigns.
struct TelemetryFieldBinding {
    quint32 sourceId = 0;
    quint16 topicId = 0;
    quint16 fieldId = 0;
    quint16 elementIndex = 0;  // 0 for a scalar field or an array's first element

    bool operator==(const TelemetryFieldBinding& other) const {
        return sourceId == other.sourceId && topicId == other.topicId && fieldId == other.fieldId &&
               elementIndex == other.elementIndex;
    }
};

}  // namespace traceview

Q_DECLARE_METATYPE(traceview::TelemetryFieldBinding)
