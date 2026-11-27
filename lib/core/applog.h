#pragma once

#include <QLoggingCategory>
#include <QString>

Q_DECLARE_LOGGING_CATEGORY(lcSerial)
Q_DECLARE_LOGGING_CATEGORY(lcUsbHid)
Q_DECLARE_LOGGING_CATEGORY(lcConnection)
Q_DECLARE_LOGGING_CATEGORY(lcApp)

namespace traceview {

// App-wide file logger: one file per run under logDirectory(), fed by a Qt
// message handler (every qC* call in the app), flushed after every line so
// a crash or hang never loses the lines explaining it.
//
// Call once, after QCoreApplication::setApplicationName()/
// setOrganizationName() (logDirectory() depends on them) and before
// constructing MainWindow.
class AppLog {
public:
    static void install();

    // Absolute path to the current session's file. Empty if install()
    // hasn't run or failed to open a file in either the normal profile
    // directory or its temp-directory fallback -- logging is best-effort
    // and never blocks startup.
    static QString currentLogFilePath();
    // Directory all session log files live in -- what a "show log folder"
    // menu action should reveal. Normally under the user's own profile (no
    // admin/elevated rights needed there on either platform); install()
    // falls back to the system temp directory if that turns out to be
    // unwritable (e.g. a locked-down AV policy), and this reflects whichever
    // one it actually used.
    static QString logDirectory();

private:
    static void messageHandler(QtMsgType type, const QMessageLogContext& context,
                               const QString& message);
};

}  // namespace traceview
