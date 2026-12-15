#pragma once

#include <QDateTime>
#include <QMetaType>
#include <QString>

#include "backend/statusseverity.h"

namespace traceview {

// One notification. `source` is the device name, empty for app messages;
// `timestamp` is local wall-clock time.
struct NotificationEntry {
    QDateTime timestamp;
    QString text;
    StatusSeverity severity = StatusSeverity::Info;
    QString source;
    // Unique within a run, assigned by NotificationLog::append(); lets the
    // panel dismiss one entry without relying on its row.
    quint64 id = 0;
};

}  // namespace traceview

Q_DECLARE_METATYPE(traceview::NotificationEntry)
