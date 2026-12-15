#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QtGlobal>
#include <functional>

#include "backend/statusseverity.h"

namespace traceview {

class BtpSession;
class ProtocolRouter;
struct BtpFrame;

// Keeps the dongle's clock in step with this computer's. Once a session is up
// it runs "dongle -clock" through the shell COMMAND_REQUEST (BTP
// docs/commands.md section 2) and, if the answer drifted past
// kDriftToleranceSecs, corrects it with "dongle -set_clock ...".
class ClockSync : public QObject {
    Q_OBJECT

public:
    using EpochProvider = std::function<qint64()>;

    explicit ClockSync(BtpSession* session, ProtocolRouter* router, QObject* parent = nullptr,
                       EpochProvider epochProvider = {});

public slots:
    // Called by BtpBackend once HELLO_RESULT arrives. The dongle's
    // (source_id, boot_id) become every COMMAND_REQUEST's target.
    void onSessionEstablished(quint32 peerSourceId, quint32 peerBootId);

signals:
    // Same signature as Backend::statusMessage: BtpBackend forwards it as is.
    void statusMessage(const QString& text, int timeoutMs,
                       traceview::StatusSeverity severity = traceview::StatusSeverity::Info);

private slots:
    void onCommandFrameReceived(const traceview::BtpFrame& frame);
    void onReplyTimeout();

private:
    enum class Pending { None, Clock, SetClock };

    void sendShellCommand(const QString& commandLine, Pending expecting);
    void requestClock();

    BtpSession* m_session;
    EpochProvider m_epochProvider;

    // Private request identity: the dongle echoes (source_id, boot_id,
    // sequence) back in COMMAND_RESULT, so it need not match HELLO's.
    quint32 m_clientSourceId;
    quint32 m_clientBootId;
    quint32 m_nextSequence = 1;

    quint32 m_targetSourceId = 0;
    quint32 m_targetBootId = 0;

    // Ignores a late COMMAND_RESULT from an attempt that already timed out.
    quint32 m_pendingSequence = 0;
    Pending m_pending = Pending::None;
    qint64 m_pendingSentAtMs = 0;

    QTimer m_replyTimer;
};

}  // namespace traceview
