#include "protocol/commandclient.h"

#include <QDateTime>
#include <QPointer>
#include <QRegularExpression>
#include <algorithm>
#include <utility>

#include "backend/plaintext.h"
#include "protocol/logseverity.h"
#include "protocol/telemetrycatalog.h"

namespace traceview {

namespace {
// commands.md 2.1/2.2: the shell action every executor defines.
constexpr quint16 kShellActionId = 0x0001;
constexpr quint16 kShellActionVersion = 0x0001;
constexpr quint8 kResultStatusSuccess = 0x00;

// Shell output as log lines: ANSI colours stripped (backend/plaintext.h),
// "! " prefixes kept, blank lines dropped.
QStringList logLines(const QString& text) {
    const QString clean = plainText(text);
    QStringList lines;
    for (const QString& line : clean.split(QLatin1Char('\n'))) {
        if (!line.trimmed().isEmpty()) {
            lines.append(line);
        }
    }
    return lines;
}

// How long before the interruption was noticed a release may have been lost.
// Generous: a dongle session only gives up after 30 s of silence.
constexpr qint64 kReleaseLostWindowMs = 30'000;

constexpr quint8 kCommand = quint8(LogSeverity::Command);
constexpr quint8 kWarn = quint8(LogSeverity::Warn);
constexpr quint8 kError = quint8(LogSeverity::Error);

}  // namespace

CommandClient::CommandClient(btp::Node& node, QObject* parent)
    : QObject(parent), m_node(node) {}

CommandClient::~CommandClient() {
    // A callback may ask again: unconfigured, that fails at once.
    m_targetSourceId = 0;
    const QHash<std::uint32_t, ResultFn> queries = std::exchange(m_queries, {});
    for (const ResultFn& done : queries) {
        done(false, tr("the connection was closed"));
    }
}

void CommandClient::configure(quint32 targetSourceId, TelemetryCatalog* catalog,
                              std::function<bool()> hasEndpointKey) {
    if (targetSourceId != m_targetSourceId) {
        // Another robot: nothing meant for the old one may reach it.
        m_controls.clear();
        m_controlOf.clear();
    }
    m_targetSourceId = targetSourceId;
    m_catalog = catalog;
    m_hasEndpointKey = std::move(hasEndpointKey);
}

quint32 CommandClient::targetBootId() const {
    return m_catalog ? m_catalog->sourceBootId(m_targetSourceId) : 0;
}

std::uint32_t CommandClient::issue(const QString& commandLine, QString* why) {
    if (commandLine.isEmpty() || m_targetSourceId == 0) {
        *why = tr("not connected to a device that takes commands");
        return 0U;
    }
    if (!m_hasEndpointKey || !m_hasEndpointKey()) {
        *why = tr("command not sent: endpoint key not configured");
        return 0U;
    }
    const quint32 bootId = targetBootId();
    if (bootId == 0) {
        *why = tr("command not sent: robot manifest not received yet");
        return 0U;
    }

    const QByteArray commandBytes = commandLine.toUtf8();
    const std::uint32_t localId = m_node.command(
        m_targetSourceId, bootId, kShellActionId, kShellActionVersion,
        reinterpret_cast<const std::uint8_t*>(commandBytes.constData()),
        static_cast<std::size_t>(commandBytes.size()));
    if (localId == 0U) {
        // Every slot taken by commands still waiting for their result, or a
        // request that does not fit the node's buffers.
        const int waiting = int(m_pending.size() + m_queries.size());
        *why = waiting == 0
                   ? tr("command not sent: could not encode or seal request")
                   : tr("command not sent: %n command(s) still waiting for a result", nullptr,
                        waiting);
    }
    return localId;
}

void CommandClient::send(const QString& commandLine) {
    if (commandLine.isEmpty() || m_targetSourceId == 0) {
        return;
    }
    QString why;
    const std::uint32_t localId = issue(commandLine, &why);
    if (localId == 0U) {
        emit statusMessage(why, 5000,
                           why.contains(QLatin1String("waiting")) ||
                                   why.contains(QLatin1String("encode"))
                               ? StatusSeverity::Error
                               : StatusSeverity::Warning);
        return;
    }
    m_pending.insert(localId, commandLine);
    m_sentMs.insert(localId, QDateTime::currentMSecsSinceEpoch());
    emit logLine(kCommand, QStringLiteral("> ") + commandLine);
}

void CommandClient::query(const QString& commandLine, ResultFn done) {
    QString why;
    const std::uint32_t localId = issue(commandLine, &why);
    if (localId == 0U) {
        done(false, why);
        return;
    }
    m_queries.insert(localId, std::move(done));
    m_sentMs.insert(localId, QDateTime::currentMSecsSinceEpoch());
}

bool CommandClient::transmit(const QString& controlId, const QString& commandLine,
                             ControlCommandKind kind, QString* why) {
    const std::uint32_t localId = issue(commandLine, why);
    if (localId == 0U) {
        return false;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_pending.insert(localId, commandLine);
    m_sentMs.insert(localId, now);
    m_controlOf.insert(localId, controlId);

    Control& control = m_controls[controlId];
    ++control.inFlight;
    if (kind == ControlCommandKind::Release) {
        control.pressOut = false;
        control.release = commandLine;
        control.releaseLocalId = localId;
        control.releaseBootId = targetBootId();
        control.releaseSentMs = now;
    } else {
        // Newer than any earlier release, which must not be repeated now.
        control.release.clear();
        control.releaseLocalId = 0;
        if (kind == ControlCommandKind::Press || kind == ControlCommandKind::Repeat) {
            control.pressOut = true;
            control.pressBootId = targetBootId();
        }
    }
    emit logLine(kCommand, QStringLiteral("> ") + commandLine);
    return true;
}

void CommandClient::keepWaiting(Control& control, const QString& commandLine,
                                ControlCommandKind kind, quint32 bootId) {
    if (!control.waiting) {
        control.waitingOrder = m_nextOrder++;
    }
    control.waiting = true;
    control.waitingLine = commandLine;
    control.waitingKind = kind;
    control.waitingBootId = bootId;
}

void CommandClient::forgetIfIdle(const QString& controlId) {
    const auto it = m_controls.constFind(controlId);
    if (it != m_controls.constEnd() && it->inFlight == 0 && !it->pressOut && !it->waiting &&
        it->release.isEmpty()) {
        m_controls.erase(it);
    }
}

bool CommandClient::sendControl(const QString& controlId, const QString& commandLine,
                                ControlCommandKind kind) {
    if (m_targetSourceId == 0 || commandLine.isEmpty()) {
        return false;
    }
    if (kind == ControlCommandKind::ValueSettled) {
        const auto it = m_controls.find(controlId);
        if (it != m_controls.end() && it->waiting && it->waitingKind == ControlCommandKind::Value) {
            it->waitingKind = ControlCommandKind::State;
            sendWaiting();
        }
        return true;
    }

    // A held button or a moving slider would repeat the same message.
    const bool announce =
        kind != ControlCommandKind::Repeat && kind != ControlCommandKind::Value;
    Control& control = m_controls[controlId];
    if (!m_linkUp) {
        if (kind == ControlCommandKind::Release && control.pressOut) {
            keepWaiting(control, commandLine, kind, control.pressBootId);
            emit statusMessage(
                tr("%1: no connection, it goes out as soon as the robot is back").arg(commandLine),
                5000, StatusSeverity::Warning);
            return true;
        }
        forgetIfIdle(controlId);
        if (announce && kind != ControlCommandKind::Release) {  // its press already said so
            emit statusMessage(tr("command not sent: no connection to the robot"), 5000,
                               StatusSeverity::Warning);
        }
        return false;
    }

    switch (kind) {
        case ControlCommandKind::Repeat:
            if (control.inFlight > 0 || control.waiting || !spareSlot()) {
                forgetIfIdle(controlId);
                return true;
            }
            break;
        case ControlCommandKind::Press:
            if (!spareSlot()) {
                forgetIfIdle(controlId);
                emit statusMessage(tr("command not sent: %n command(s) still waiting for a result",
                                      nullptr, outstanding()),
                                   5000, StatusSeverity::Error);
                return false;
            }
            break;
        case ControlCommandKind::Value:
            if (control.inFlight > 0 || control.waiting || !spareSlot()) {
                keepWaiting(control, commandLine, kind, 0);
                return true;
            }
            break;
        case ControlCommandKind::Release:
        case ControlCommandKind::State:
            if (outstanding() >= kMaxOutstanding) {
                keepWaiting(control, commandLine, kind, control.pressOut ? control.pressBootId : 0);
                return true;
            }
            break;
        case ControlCommandKind::ValueSettled:
            break;
    }

    // Newer than whatever this control had waiting.
    control.waiting = false;
    QString why;
    if (transmit(controlId, commandLine, kind, &why)) {
        return true;
    }
    forgetIfIdle(controlId);
    if (announce) {
        emit statusMessage(why, 5000, StatusSeverity::Warning);
    }
    return false;
}

void CommandClient::sendWaiting() {
    const auto rank = [](ControlCommandKind kind) {
        switch (kind) {
            case ControlCommandKind::Release:
                return 0;
            case ControlCommandKind::Value:
                return 2;
            default:
                return 1;
        }
    };
    while (m_linkUp && outstanding() < kMaxOutstanding) {
        QString next;
        const Control* best = nullptr;
        for (auto it = m_controls.constBegin(); it != m_controls.constEnd(); ++it) {
            if (!it->waiting || (it->waitingKind == ControlCommandKind::Value &&
                                 (it->inFlight > 0 || !spareSlot()))) {
                continue;
            }
            if (!best || rank(it->waitingKind) < rank(best->waitingKind) ||
                (rank(it->waitingKind) == rank(best->waitingKind) &&
                 it->waitingOrder < best->waitingOrder)) {
                best = &*it;
                next = it.key();
            }
        }
        if (!best) {
            return;
        }
        const QString line = best->waitingLine;
        const ControlCommandKind kind = best->waitingKind;
        const quint32 bootId = best->waitingBootId;
        const quint32 currentBootId = targetBootId();
        if (kind == ControlCommandKind::Release && currentBootId == 0) {
            return;  // the robot has not introduced itself yet: next tick
        }
        m_controls[next].waiting = false;
        if (bootId != 0 && currentBootId != bootId) {
            // A restarted robot has forgotten the press this was to end.
            m_controls[next].pressOut = false;
            forgetIfIdle(next);
            emit logLine(kWarn, tr("%1: not sent, the robot restarted meanwhile").arg(line));
            continue;
        }
        QString why;
        if (!transmit(next, line, kind, &why)) {
            if (kind == ControlCommandKind::Release) {
                m_controls[next].waiting = true;
                return;
            }
            forgetIfIdle(next);
            emit statusMessage(why, 5000, StatusSeverity::Warning);
        }
    }
}

void CommandClient::setLinkUp(bool up) {
    if (up == m_linkUp) {
        return;
    }
    m_linkUp = up;
    m_peerHeard = true;
    if (up) {
        linkRestored();
        return;
    }
    linkInterrupted();
    bool dropped = false;
    const QStringList ids = m_controls.keys();
    for (const QString& id : ids) {
        Control& control = m_controls[id];
        if (control.waiting && control.waitingKind != ControlCommandKind::Release) {
            control.waiting = false;
            dropped = true;
            forgetIfIdle(id);
        }
    }
    if (dropped) {
        emit statusMessage(tr("connection lost: the commands still waiting were discarded"), 8000,
                           StatusSeverity::Warning);
    }
}

void CommandClient::setPeerHeard(bool heard) {
    if (heard == m_peerHeard || !m_linkUp) {
        return;
    }
    m_peerHeard = heard;
    if (heard) {
        linkRestored();
    } else {
        linkInterrupted();
    }
}

void CommandClient::linkInterrupted() {
    if (m_interruptedMs < 0) {
        m_interruptedMs = QDateTime::currentMSecsSinceEpoch();
    }
}

void CommandClient::linkRestored() {
    if (m_interruptedMs >= 0) {
        const qint64 since = m_interruptedMs - kReleaseLostWindowMs;
        m_interruptedMs = -1;
        for (Control& control : m_controls) {
            if (!control.release.isEmpty() && !control.waiting && control.releaseSentMs >= since) {
                keepWaiting(control, control.release, ControlCommandKind::Release,
                            control.releaseBootId);
            }
        }
    }
    sendWaiting();
}

void CommandClient::settleControl(std::uint32_t localId, bool completed) {
    const auto of = m_controlOf.constFind(localId);
    if (of == m_controlOf.constEnd()) {
        return;
    }
    const QString controlId = *of;
    m_controlOf.erase(of);
    const auto it = m_controls.find(controlId);
    if (it == m_controls.end()) {
        return;
    }
    it->inFlight = qMax(0, it->inFlight - 1);
    if (completed && it->releaseLocalId == localId) {
        it->release.clear();
        it->releaseLocalId = 0;
    }
    forgetIfIdle(controlId);
}

void CommandClient::notifyOutcome(OutcomeSource source) {
    const QPointer<CommandClient> self(this);
    const btp::CommandOutcome& outcome = m_node.command_outcome();
    // Only a fresh outcome may settle a request (see the header).
    if (source == OutcomeSource::Received) {
        if (outcome.event == btp::CommandEvent::Completed && m_sentMs.contains(outcome.local_id)) {
            settleCompleted(outcome);
        }
    } else {
        constexpr qint64 kTimeoutMs = qint64(btp::kCommandTimeoutMs);
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        QList<std::uint32_t> expired;
        for (auto it = m_sentMs.constBegin(); it != m_sentMs.constEnd(); ++it) {
            const qint64 age = now - it.value();
            const bool reported = outcome.event == btp::CommandEvent::TimedOut &&
                                  outcome.local_id == it.key() && age >= kTimeoutMs - 250;
            if (reported || age >= kTimeoutMs) {
                expired.append(it.key());
            }
        }
        std::sort(expired.begin(), expired.end());
        for (const std::uint32_t localId : std::as_const(expired)) {
            settleTimeout(localId);
            if (!self) {
                return;  // a callback closed the connection
            }
        }
    }
    if (self) {
        sendWaiting();
    }
}

void CommandClient::settleTimeout(std::uint32_t localId) {
    m_sentMs.remove(localId);
    settleControl(localId, false);
    if (m_queries.contains(localId)) {
        const ResultFn done = m_queries.take(localId);
        done(false, tr("no result within 5 s"));
        return;
    }
    if (!m_pending.contains(localId)) {
        return;
    }
    const QString command = m_pending.take(localId);
    // btp::kCommandTimeoutMs (5 s): a long command (a homing, say) may
    // still be running on the robot, whose late result is then dropped.
    emit statusMessage(tr("%1: no result within 5 s (it may still be running)").arg(command), 5000,
                       StatusSeverity::Warning);
    emit logLine(kWarn, tr("%1: no result within 5 s; it may still be running").arg(command));
}

void CommandClient::settleCompleted(const btp::CommandOutcome& outcome) {
    // Success is not implied by arriving at all: status, error_code and
    // message are whatever the action decided. Copied before any callback,
    // which may send again and overwrite the node's outcome.
    const quint8 status = outcome.status;
    const quint16 errorCode = outcome.error_code;
    const QString message = plainText(QString::fromUtf8(
        reinterpret_cast<const char*>(outcome.message.data), int(outcome.message.size)));
    const std::uint32_t localId = outcome.local_id;

    m_sentMs.remove(localId);
    settleControl(localId, true);
    if (m_queries.contains(localId)) {
        const ResultFn done = m_queries.take(localId);
        done(status == kResultStatusSuccess, message);
        return;
    }
    if (!m_pending.contains(localId)) {
        return;
    }
    const QString command = m_pending.take(localId);
    if (status != kResultStatusSuccess) {
        emit statusMessage(tr("command failed (status 0x%1, error 0x%2): %3")
                               .arg(status, 2, 16, QChar('0'))
                               .arg(errorCode, 4, 16, QChar('0'))
                               .arg(message),
                           8000, StatusSeverity::Error);
        for (const QString& line : logLines(message)) {
            emit logLine(kError, line);
        }
        emit logLine(kError, tr("%1 failed (status 0x%2)")
                                 .arg(command)
                                 .arg(status, 2, 16, QChar('0')));
        return;
    }
    emit statusMessage(message.isEmpty() ? tr("command result: (empty)")
                                         : tr("command result: %1").arg(message),
                       8000, StatusSeverity::Success);
    for (const QString& line : logLines(message)) {
        emit logLine(kCommand, line);
    }
}

}  // namespace traceview
