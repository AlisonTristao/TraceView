#pragma once

#include <QHash>
#include <QJSValue>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <memory>

#include "backend/statusseverity.h"
#include "telemetry/deviceinforecord.h"

class QJSEngine;
class QTimer;

namespace traceview {

class ScriptWatchdog;

// One device's JavaScript engine. The script defines onTelemetry(sample),
// onTerminal(text), onConnectionChange(connected), onStatus(text, severity)
// and onDeviceInfo(info); it calls back through the `device` object
// (log, sendCommand, sendTerminal, setInterval/setTimeout and their clears).
//
// One per Device, created with its DeviceConnection by MainWindow, which
// feeds the handle*() calls whether or not the editor
// (DiagramBlockConfigDialog) is open. Scripts run on the GUI thread, so a
// call that runs too long is interrupted and the script stopped
// (ScriptWatchdog).
class DiagramScriptRuntime : public QObject {
    Q_OBJECT

public:
    enum class State {
        Empty,    // no script
        Blocked,  // not accepted on this machine (ScriptTrust), never evaluated
        Running,
        Failed,   // did not evaluate
        Stopped,  // interrupted: a call ran too long
    };

    // A shorter timer interval is raised to this; timers past the maximum are
    // refused.
    static constexpr int kMinTimerIntervalMs = 10;
    static constexpr int kMaxTimers = 64;

    explicit DiagramScriptRuntime(QObject* parent = nullptr);
    ~DiagramScriptRuntime() override;

    // The only way a script starts, whoever asks for it: a script ScriptTrust
    // does not know is held back (State::Blocked) without being evaluated.
    // Replaces the running script with `source`: discards the previous
    // QJSEngine (and any state it held) and evaluates the new one fresh.
    // Returns false if it was held back and -- with errorOccurred() -- if `source` itself
    // fails to parse/evaluate; the runtime is left with an empty script in
    // that case (no handlers, no timers), not the old one.
    bool setScript(const QString& source);
    // Makes `source` the running script; one that is already current keeps
    // running with its state (and one that failed is not tried again).
    void syncScript(const QString& source);
    // What setScript() was last given, even if it failed.
    const QString& script() const {
        return m_script;
    }
    State state() const {
        return m_state;
    }
    bool isRunning() const {
        return m_state == State::Running;
    }
    // There is a script and it is not running, for whatever reason.
    bool isOff() const {
        return m_state != State::Running && m_state != State::Empty;
    }

    // Calls the script's onTelemetry(sample) function, if it defined one --
    // a no-op otherwise. `sample` is handed over as a plain JS object with
    // topicId/fieldId/elementIndex/value/timestampUs properties.
    void handleTelemetry(quint16 topicId, quint16 fieldId, quint16 elementIndex, double value,
                         quint64 timestampUs);
    // Calls the script's onTerminal(text) function, if it defined one.
    void handleTerminal(const QString& text);
    // Calls the script's onConnectionChange(connected) function, if it
    // defined one -- mirrors DeviceConnection::connectionStateChanged.
    void handleConnectionChange(bool connected);
    // onStatus(text, severity) for this device's status messages; severity
    // as "info"/"success"/"warning"/"error".
    void handleStatus(const QString& text, traceview::StatusSeverity severity);
    // Calls the script's onDeviceInfo(info) function, if it defined one --
    // mirrors DeviceConnection::deviceInfoReported. `info` is handed over as
    // an array of {key, label, value} objects, one per DeviceInfoRecord.
    void handleDeviceInfo(const QVector<traceview::DeviceInfoRecord>& info);

    // The last kMaxLogHistory log and error lines, oldest first. In memory
    // only.
    QStringList recentLog() const {
        return m_logHistory;
    }
    // How many lines were ever written, and those written after such a count
    // as far as recentLog() still has them: its size stops growing once full.
    qint64 logLinesWritten() const {
        return m_logLinesWritten;
    }
    QStringList logSince(qint64 mark) const {
        return m_logHistory.mid(m_logHistory.size() -
                                qBound<qint64>(0, m_logLinesWritten - mark, m_logHistory.size()));
    }

    // device.log(text) from the script.
    Q_INVOKABLE void log(const QString& text);
    // device.sendCommand(text) -- relayed outward as sendCommandRequested().
    Q_INVOKABLE void sendCommand(const QString& text);
    // device.sendTerminal(text) -- relayed outward as sendTerminalRequested().
    Q_INVOKABLE void sendTerminal(const QString& text);
    // Returns 0 if `fn` is not callable, `ms` < 0 or kMaxTimers are live. Every timer stops when
    // the script is replaced or the runtime destroyed.
    Q_INVOKABLE int setInterval(const QJSValue& callback, int intervalMs);
    // device.clearInterval(id) -- no-op for an unknown or already-fired id.
    Q_INVOKABLE void clearInterval(int id);
    // device.setTimeout(fn, ms) -- calls `fn` once, `ms` milliseconds from
    // now. Same id space as setInterval(); clearTimeout()/clearInterval()
    // are interchangeable, same as in a browser.
    Q_INVOKABLE int setTimeout(const QJSValue& callback, int delayMs);
    // device.clearTimeout(id) -- no-op for an unknown or already-fired id.
    Q_INVOKABLE void clearTimeout(int id);

signals:
    void stateChanged();
    // A device.log() call, or the result of console.log() (QJSEngine wires
    // that to qDebug() by default; this app has no interest in the app log
    // for script output, so log() is the one console-like surface offered).
    void logMessage(const QString& text);
    // A script parse/evaluate/callback error -- includes the line number
    // when QJSEngine reports one.
    void errorOccurred(const QString& text);
    void sendCommandRequested(const QString& text);
    void sendTerminalRequested(const QString& text);

private:
    void callIfDefined(const QString& functionName, const QJSValueList& args);
    // The script's global `functionName`, or undefined when there is no
    // script (and so no engine) at all.
    QJSValue callbackNamed(const QString& functionName) const;
    // Shared by callIfDefined() (looked up by name) and the timer callbacks
    // (already held as a QJSValue) -- calling and reporting a callback error
    // is otherwise identical either way.
    void invokeCallback(QJSValue callback, const QJSValueList& args);
    void appendToHistory(const QString& line);
    int startTimer(const QJSValue& callback, int intervalMs, bool repeating);
    void stopTimer(int id);
    // Stops and deletes every live timer -- called before
    // the QJSEngine they close over is discarded, and from the destructor.
    void clearAllTimers();
    // Leaves nothing of the current script alive.
    void discardEngine();
    void setState(State state);
    void reportError(const QString& message);
    // Bracket every call into the engine. endCall() is false when the call
    // was interrupted; the script is stopped by then.
    void beginCall();
    bool endCall();

    QJSEngine* m_engine = nullptr;  // only while a script is running
    QString m_script;
    State m_state = State::Empty;
    std::shared_ptr<ScriptWatchdog> m_watchdog;  // from the first script on
    int m_callDepth = 0;  // a script's command can call back into it
    bool m_timerLimitReported = false;
    QStringList m_logHistory;
    qint64 m_logLinesWritten = 0;
    QHash<int, QTimer*> m_timers;
    int m_nextTimerId = 1;
};

}  // namespace traceview
