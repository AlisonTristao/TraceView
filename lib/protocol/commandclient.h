#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QtGlobal>
#include <btp/node.hpp>
#include <functional>

#include "backend/controlcommand.h"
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
// Received. When several time out in one tick the outcome names only the
// last, so a Tick also settles every request past the timeout itself.
//
// Dashboard controls go through sendControl(), which keeps at most one
// waiting command per control (the newest) and sends it when a slot frees:
// releases first, then switch and final slider positions, then values on the
// way. One slot is kept free of presses, repeats and moving sliders, so a
// release normally goes out at once.
class CommandClient : public QObject {
    Q_OBJECT

public:
    // Requests the node holds at once (BtpBackend's MaxCommands).
    static constexpr int kMaxOutstanding = 4;

    explicit CommandClient(btp::Node& node, QObject* parent = nullptr);
    // Every query() still waiting is answered with a failure.
    ~CommandClient() override;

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

    // One command of the dashboard control `controlId`, see ControlCommandKind.
    // False when it was refused (link down, target unknown, no slot for a
    // press): it neither went out nor waits to.
    bool sendControl(const QString& controlId, const QString& commandLine,
                     ControlCommandKind kind);

    // Whether the session to the robot is up. Going down drops the waiting
    // switch and slider commands: replayed on reconnect they would move a
    // robot nobody is looking at any more. A release is the exception. If its
    // press went out and it may not have arrived, the robot can still be
    // moving, so it goes out once on reconnect, unless the robot restarted
    // or the same control sent something newer.
    void setLinkUp(bool up);
    // Hub child: whether the dongle hears the robot. Out of range counts as
    // an interruption for releases (above), but commands are still tried.
    void setPeerHeard(bool heard);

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

    // What sendControl() knows about one control.
    struct Control {
        int inFlight = 0;
        // Sent a press whose release has not gone out yet, and to which boot.
        bool pressOut = false;
        quint32 pressBootId = 0;
        // The command waiting for a slot or for the link.
        bool waiting = false;
        QString waitingLine;
        ControlCommandKind waitingKind = ControlCommandKind::State;
        quint64 waitingOrder = 0;
        quint32 waitingBootId = 0;  // releases: only for this boot
        // The last release sent, until its result arrives.
        QString release;
        std::uint32_t releaseLocalId = 0;
        quint32 releaseBootId = 0;
        qint64 releaseSentMs = 0;
    };

    // local_id of the request, or 0 with `why` filled.
    std::uint32_t issue(const QString& commandLine, QString* why);
    // issue() plus the bookkeeping of a user-visible command. Emits last.
    bool transmit(const QString& controlId, const QString& commandLine, ControlCommandKind kind,
                  QString* why);
    void keepWaiting(Control& control, const QString& commandLine, ControlCommandKind kind,
                     quint32 bootId);
    // Sends what waits, most important first, while slots are free.
    void sendWaiting();
    void linkInterrupted();
    void linkRestored();
    void forgetIfIdle(const QString& controlId);
    int outstanding() const {
        return int(m_sentMs.size());
    }
    // A slot besides the one kept for releases and final positions.
    bool spareSlot() const {
        return outstanding() < kMaxOutstanding - 1;
    }
    quint32 targetBootId() const;

    void settleTimeout(std::uint32_t localId);
    void settleCompleted(const btp::CommandOutcome& outcome);
    void settleControl(std::uint32_t localId, bool completed);

    QHash<std::uint32_t, QString> m_pending;  // local_id -> command line
    QHash<std::uint32_t, ResultFn> m_queries;  // local_id -> query() callback
    QHash<std::uint32_t, qint64> m_sentMs;     // local_id -> when it went out (both kinds)

    QHash<QString, Control> m_controls;
    QHash<std::uint32_t, QString> m_controlOf;  // local_id -> control id
    quint64 m_nextOrder = 0;
    bool m_linkUp = false;
    bool m_peerHeard = true;
    qint64 m_interruptedMs = -1;  // when the link or the robot was lost
};

}  // namespace traceview
