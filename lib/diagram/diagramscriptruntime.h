#pragma once

#include <QHash>
#include <QJSValue>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include "backend/statusseverity.h"
#include "telemetry/deviceinforecord.h"

class QJSEngine;
class QTimer;

namespace traceview {

// One device's JavaScript engine. The script defines onTelemetry(sample),
// onTerminal(text), onConnectionChange(connected), onStatus(text, severity)
// and onDeviceInfo(info); it calls back through the `device` object
// (log, sendCommand, sendTerminal, setInterval/setTimeout and their clears).
//
// One per Device, created with its DeviceConnection by MainWindow, which
// feeds the handle*() calls whether or not the editor
// (DiagramBlockConfigDialog) is open.
class DiagramScriptRuntime : public QObject {
    Q_OBJECT

public:
    explicit DiagramScriptRuntime(QObject* parent = nullptr);
    ~DiagramScriptRuntime() override;

    // Replaces the running script with `source`: discards the previous
    // QJSEngine (and any state it held) and evaluates the new one fresh.
    // Returns false -- and emits errorOccurred() -- if `source` itself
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
    bool isRunning() const {
        return m_engine != nullptr;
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

    // device.log(text) from the script.
    Q_INVOKABLE void log(const QString& text);
    // device.sendCommand(text) -- relayed outward as sendCommandRequested().
    Q_INVOKABLE void sendCommand(const QString& text);
    // device.sendTerminal(text) -- relayed outward as sendTerminalRequested().
    Q_INVOKABLE void sendTerminal(const QString& text);
    // Returns 0 if `fn` is not callable or `ms` < 0. Every timer stops when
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

    QJSEngine* m_engine = nullptr;  // only while a script is running
    QString m_script;
    QStringList m_logHistory;
    QHash<int, QTimer*> m_timers;
    int m_nextTimerId = 1;
};

}  // namespace traceview
