#pragma once

#include <QMetaType>
#include <QString>
#include <QVector>

namespace traceview {

// One source_info entry (BTP commands.md 3.12): `key` stable ("fw_version"),
// `label` for display (may be empty: use `key`), `value` as text. Live
// session state, never persisted.
struct DeviceInfoRecord {
    QString key;
    QString label;
    QString value;
};

}  // namespace traceview

// Passed through Backend::deviceInfoReported (a QVector of these) and stored in
// QVariant by QSignalSpy in the tests -- both need the metatype registered.
Q_DECLARE_METATYPE(traceview::DeviceInfoRecord)
