#pragma once

#include <QVector>
#include <QWidget>

#include "protocol/logentry.h"

class QTableWidget;

namespace traceview {

class BusySpinner;

// The Logs tab: lists the entries of a bally_OS ".blog" file
// (protocol/logfilereader.h), read-only. Nothing here is persisted.
class LogViewer : public QWidget {
    Q_OBJECT

public:
    explicit LogViewer(QWidget* parent = nullptr);

    // Parses on a background thread with a BusySpinner showing, then fills
    // the table, or warns if the file cannot be opened.
    void openFile(const QString& filePath);

private:
    void populateTable(const QVector<LogEntry>& entries);

    QTableWidget* m_table;
    BusySpinner* m_spinner;
};

}  // namespace traceview
