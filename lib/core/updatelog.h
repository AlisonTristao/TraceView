#pragma once

#include <QString>

namespace traceview {

// update.log, next to the session logs: what each self-update attempt did.
// Unlike AppLog's one file per run it is a single file kept across launches,
// because an update spans two of them, and the installer scripts append to
// it after TraceView has closed (see updater/updateinstaller.cpp). Part of
// every bug report (crash/crashreport.h).
namespace UpdateLog {

// $TRACEVIEW_UPDATE_LOG when set (tests), else <log directory>/update.log.
QString filePath();

// Appends one timestamped line. Best effort: never blocks an update.
void write(const QString& message);

}  // namespace UpdateLog

}  // namespace traceview
