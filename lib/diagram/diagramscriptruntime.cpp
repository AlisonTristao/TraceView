#include "diagramscriptruntime.h"

#include <QJSEngine>
#include <QTimer>
#include <utility>

#include "diagram/scripttrust.h"
#include "diagram/scriptwatchdog.h"

namespace traceview {

namespace {
constexpr int kMaxLogHistory = 200;
}  // namespace

// No engine until setScript() gets a non-empty script: every device owns a
// runtime, and most never get a script, so an idle device should cost
// nothing per sample.
DiagramScriptRuntime::DiagramScriptRuntime(QObject* parent) : QObject(parent) {}

DiagramScriptRuntime::~DiagramScriptRuntime() {
    clearAllTimers();
}

bool DiagramScriptRuntime::setScript(const QString& source) {
    discardEngine();
    m_script = source;
    m_timerLimitReported = false;

    if (source.trimmed().isEmpty()) {
        setState(State::Empty);
        return true;
    }

    if (!ScriptTrust::isAccepted(source)) {
        setState(State::Blocked);
        return false;
    }

    if (!m_watchdog) {
        m_watchdog = ScriptWatchdog::shared();
    }
    m_engine = new QJSEngine(this);
    // Without a parent the engine would own `device`, i.e. delete this.
    QJSEngine::setObjectOwnership(this, QJSEngine::CppOwnership);
    m_engine->globalObject().setProperty("device", m_engine->newQObject(this));

    beginCall();
    const QJSValue result = m_engine->evaluate(source);
    if (!endCall()) {
        return false;
    }
    if (result.isError()) {
        const QString message = tr("Line %1: %2")
                                    .arg(result.property("lineNumber").toInt())
                                    .arg(result.toString());
        // Functions are hoisted and timers may have started before the error.
        discardEngine();
        setState(State::Failed);
        reportError(message);
        return false;
    }
    setState(State::Running);
    return true;
}

void DiagramScriptRuntime::syncScript(const QString& source) {
    if (source != m_script) {
        setScript(source);
    }
}

void DiagramScriptRuntime::discardEngine() {
    // Timers first: each closes over a QJSValue of the engine, and one firing
    // afterwards would call into a dead engine.
    clearAllTimers();
    delete m_engine;
    m_engine = nullptr;
}

void DiagramScriptRuntime::setState(State state) {
    if (m_state == state) {
        return;
    }
    m_state = state;
    emit stateChanged();
}

void DiagramScriptRuntime::reportError(const QString& message) {
    appendToHistory(tr("Error: %1").arg(message));
    emit errorOccurred(message);
}

void DiagramScriptRuntime::beginCall() {
    if (m_callDepth++ == 0) {
        m_watchdog->begin(m_engine);
    }
}

bool DiagramScriptRuntime::endCall() {
    if (--m_callDepth > 0) {
        // Inside another call into the same engine: the outer one, which is
        // still on its stack, stops the script.
        return !m_engine->isInterrupted();
    }
    if (!m_watchdog->end()) {
        return true;
    }
    discardEngine();
    setState(State::Stopped);
    reportError(tr("The script was stopped: one call ran for more than %1 s.")
                    .arg(ScriptWatchdog::kCallLimitMs / 1000));
    return false;
}

void DiagramScriptRuntime::handleTelemetry(quint16 topicId, quint16 fieldId, quint16 elementIndex,
                                           double value, quint64 timestampUs) {
    // Looked up before building the sample: this runs for every telemetry
    // element, and a script without onTelemetry should not pay for a JS
    // object it would never see.
    const QJSValue callback = callbackNamed(QStringLiteral("onTelemetry"));
    if (!callback.isCallable()) {
        return;
    }
    QJSValue sample = m_engine->newObject();
    sample.setProperty("topicId", topicId);
    sample.setProperty("fieldId", fieldId);
    sample.setProperty("elementIndex", elementIndex);
    sample.setProperty("value", value);
    sample.setProperty("timestampUs", double(timestampUs));
    invokeCallback(callback, {sample});
}

void DiagramScriptRuntime::handleTerminal(const QString& text) {
    callIfDefined("onTerminal", {text});
}

void DiagramScriptRuntime::handleConnectionChange(bool connected) {
    callIfDefined("onConnectionChange", {connected});
}

void DiagramScriptRuntime::handleStatus(const QString& text, traceview::StatusSeverity severity) {
    callIfDefined("onStatus", {text, QString::fromLatin1(statusSeverityKey(severity))});
}

void DiagramScriptRuntime::handleDeviceInfo(const QVector<traceview::DeviceInfoRecord>& info) {
    const QJSValue callback = callbackNamed(QStringLiteral("onDeviceInfo"));
    if (!callback.isCallable()) {
        return;
    }
    QJSValue array = m_engine->newArray(info.size());
    for (int i = 0; i < info.size(); ++i) {
        QJSValue entry = m_engine->newObject();
        entry.setProperty("key", info[i].key);
        entry.setProperty("label", info[i].label);
        entry.setProperty("value", info[i].value);
        array.setProperty(i, entry);
    }
    invokeCallback(callback, {array});
}

void DiagramScriptRuntime::log(const QString& text) {
    appendToHistory(text);
    emit logMessage(text);
}

void DiagramScriptRuntime::sendCommand(const QString& text) {
    emit sendCommandRequested(text);
}

void DiagramScriptRuntime::sendTerminal(const QString& text) {
    emit sendTerminalRequested(text);
}

int DiagramScriptRuntime::setInterval(const QJSValue& callback, int intervalMs) {
    return startTimer(callback, intervalMs, /*repeating=*/true);
}

void DiagramScriptRuntime::clearInterval(int id) {
    stopTimer(id);
}

int DiagramScriptRuntime::setTimeout(const QJSValue& callback, int delayMs) {
    return startTimer(callback, delayMs, /*repeating=*/false);
}

void DiagramScriptRuntime::clearTimeout(int id) {
    stopTimer(id);
}

QJSValue DiagramScriptRuntime::callbackNamed(const QString& functionName) const {
    return m_engine ? m_engine->globalObject().property(functionName) : QJSValue();
}

void DiagramScriptRuntime::callIfDefined(const QString& functionName, const QJSValueList& args) {
    invokeCallback(callbackNamed(functionName), args);
}

void DiagramScriptRuntime::invokeCallback(QJSValue callback, const QJSValueList& args) {
    if (!callback.isCallable()) {
        return;
    }
    beginCall();
    const QJSValue result = callback.call(args);
    if (endCall() && result.isError()) {
        const QString message = tr("Line %1: %2")
                                    .arg(result.property("lineNumber").toInt())
                                    .arg(result.toString());
        reportError(message);
    }
}

int DiagramScriptRuntime::startTimer(const QJSValue& callback, int intervalMs, bool repeating) {
    if (!callback.isCallable() || intervalMs < 0) {
        return 0;
    }
    if (m_timers.size() >= kMaxTimers) {
        if (!m_timerLimitReported) {
            m_timerLimitReported = true;
            reportError(tr("Too many timers: only %1 can run at once.").arg(kMaxTimers));
        }
        return 0;
    }
    const int id = m_nextTimerId++;
    auto* timer = new QTimer(this);
    timer->setSingleShot(!repeating);
    timer->setInterval(qMax(intervalMs, kMinTimerIntervalMs));
    connect(timer, &QTimer::timeout, this, [this, id, repeating, callback]() {
        invokeCallback(callback, {});
        if (!repeating) {
            stopTimer(id);
        }
    });
    m_timers.insert(id, timer);
    timer->start();
    return id;
}

void DiagramScriptRuntime::stopTimer(int id) {
    if (QTimer* timer = m_timers.take(id)) {
        timer->stop();
        timer->deleteLater();
    }
}

void DiagramScriptRuntime::clearAllTimers() {
    for (QTimer* timer : std::as_const(m_timers)) {
        timer->stop();
        timer->deleteLater();
    }
    m_timers.clear();
}

void DiagramScriptRuntime::appendToHistory(const QString& line) {
    m_logHistory.append(line);
    ++m_logLinesWritten;
    if (m_logHistory.size() > kMaxLogHistory) {
        m_logHistory.removeFirst();
    }
}

}  // namespace traceview
