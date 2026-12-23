#pragma once

#include <QString>
#include <QVector>

#include "protocol/logentry.h"

namespace traceview {

// Reads a bally_OS ".blog" file: back-to-back BTP v1 LOG frames with no
// header or manifest (bally_OS Logger.cpp flush_logs_to()), fragmented with
// the EspNow transport profile, so it decodes with that profile.
//
// The firmware writes each record's fragments in order, so reassembly is a
// plain sequential accumulator, not btp::Reassembler: a fragment that does
// not extend the current record just ends it. Pure parser, no UI.
class LogFileReader {
public:
    // Returns false only if the file cannot be opened. Bad or truncated frames
    // are skipped and counted, going on from the next frame start, so a file
    // still being written opens fine.
    bool load(const QString& filePath);

    QVector<LogEntry> entries() const {
        return m_entries;
    }
    QString lastError() const {
        return m_lastError;
    }
    int skippedFrameCount() const {
        return m_skippedFrameCount;
    }

private:
    QVector<LogEntry> m_entries;
    QString m_lastError;
    int m_skippedFrameCount = 0;
};

}  // namespace traceview
