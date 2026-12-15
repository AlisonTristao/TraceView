#pragma once

#include <QObject>
#include <QVector>

#include "diagnostics/framelogentry.h"
#include "protocol/btpframe.h"

namespace traceview {

// App-wide capture for the BTP traffic monitor, fed by MainWindow from every
// BtpBackend and tagged by device. A bounded ring (kCapacity); `seq` keeps
// climbing across evictions as a stable row identity. No filtering here:
// hiding TELEMETRY and pausing are view-level (BtpMonitorTab).
class FrameLog : public QObject {
    Q_OBJECT

public:
    static constexpr int kCapacity = 2000;

    explicit FrameLog(QObject* parent = nullptr);

    // Oldest-first, at most the configured capacity entries.
    const QVector<FrameLogEntry>& entries() const {
        return m_entries;
    }

    // Records one observed frame. `wallClock` is stamped here.
    void recordFrame(FrameDirection direction, const QString& deviceId, const QString& deviceName,
                     const BtpFrame& frame);
    // Records one decode/reassembly failure reported for `deviceId`.
    void recordDecodeError(const QString& deviceId, const QString& deviceName,
                           const QString& reason);

    void clear();

signals:
    // `entry` is the one just appended; `droppedOldest` true when it evicted
    // the front entry (kCapacity reached).
    void entryAdded(const traceview::FrameLogEntry& entry, bool droppedOldest);
    void cleared();

private:
    void append(FrameLogEntry entry);

    QVector<FrameLogEntry> m_entries;
    quint64 m_nextSeq = 1;
    int m_capacity = kCapacity;
};

}  // namespace traceview
