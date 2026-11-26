#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QtGlobal>
#include <btp/node.hpp>
#include <functional>

#include "backend/statusseverity.h"

namespace traceview {

class TelemetryCatalog;

// Sends shell COMMAND_REQUESTs (action 1, BTP docs/commands.md 2.1) to one
// target and reports each COMMAND_RESULT via statusMessage() and logLine()
// (the device's log panel; the terminal would garble the robot's line
// editor). Control widgets reach a robot this way rather than TERMINAL_IN,
// which bally_OS drops on channel B.
//
// The wire half (encode, seal, correlate, time out) is btp::Node's
// command()/command_outcome(). This class adds the policy: refuse with no
// target, no endpoint key or no free slot, and the user-facing text. Several
// requests may be outstanding (up to the node's MaxCommands), so a stop
// pressed during a homing is not dropped.
//
// BtpBackend calls notifyOutcome() after NodeRx::CommandHandled (Received)
// and after every node.tick() (Tick, the only way a TimedOut shows up).
// command_outcome() is the last outcome, kept until the next, and its
// local_id slot is reused: so a Tick only reports a TimedOut for a request
// out for about the node's timeout, and a Completed only counts when just
// Received.
class CommandClient : public QObject {
    Q_OBJECT

public:
    explicit CommandClient(btp::Node& node, QObject* parent = nullptr);

    // `targetSourceId`: the robot addressed (0 = unconfigured). `hasEndpointKey`
    // is asked at send() time so a command never goes to a robot in the
    // clear: the node itself would just send cleartext without a seal.
    void configure(quint32 targetSourceId, TelemetryCatalog* catalog,
                  std::function<bool()> hasEndpointKey);

public slots:
    // Silent no-op when unconfigured; otherwise a status message says why
    // nothing went out (no key, target boot_id unknown, every slot busy).
    void send(const QString& commandLine);

public:
    // For code, not the user: `done` runs exactly once with the output or the
    // reason it failed, and nothing reaches the status bar or log panel (how
    // TraceKit's "cfg -json 3" is read).
    using ResultFn = std::function<void(bool ok, const QString& output)>;
    void query(const QString& commandLine, ResultFn done);

signals:
    void statusMessage(const QString& text, int timeoutMs,
                       traceview::StatusSeverity severity = traceview::StatusSeverity::Info);
    // "> line" as sent, then the plain-text result, one line per emission,
    // for the device's log panel. `severity` is a traceview::LogSeverity.
    void logLine(quint8 severity, const QString& text);

public:
    // See the class comment. Reads node.command_outcome() itself; safe to
    // call unconditionally.
    enum class OutcomeSource { Received, Tick };
    void notifyOutcome(OutcomeSource source);

private:
    btp::Node& m_node;
    TelemetryCatalog* m_catalog = nullptr;

    quint32 m_targetSourceId = 0;
    std::function<bool()> m_hasEndpointKey;

    // local_id of the request, or 0 with `why` filled.
    std::uint32_t issue(const QString& commandLine, QString* why);

    QHash<std::uint32_t, QString> m_pending;  // local_id -> command line
    QHash<std::uint32_t, ResultFn> m_queries;  // local_id -> query() callback
    QHash<std::uint32_t, qint64> m_sentMs;     // local_id -> when it went out (both kinds)
};

}  // namespace traceview
