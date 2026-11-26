#pragma once

#include <QAbstractTableModel>
#include <QVector>

#include "protocol/logentry.h"

namespace traceview {

// One LOG record per row, oldest first, in logs/logviewer.h's columns.
// Bounded at kCapacity (oldest dropped) so a session-long stream stays fast.
class RobotLogModel : public QAbstractTableModel {
    Q_OBJECT

public:
    enum Column {
        TimestampColumn = 0,
        SeverityColumn,
        SourceIdColumn,
        BootIdColumn,
        SequenceColumn,
        MessageColumn,
        ColumnCount
    };

    static constexpr int kCapacity = 5000;

    explicit RobotLogModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

    void appendEntry(const LogEntry& entry);
    void clear();

private:
    QVector<LogEntry> m_entries;
};

}  // namespace traceview
