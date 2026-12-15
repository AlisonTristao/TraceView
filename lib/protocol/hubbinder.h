#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QtGlobal>

#include "backend/statusseverity.h"

namespace traceview {

class BtpSession;
class ProtocolRouter;
struct BtpFrame;

// Tells the hub which robot each child device talks to, by running
// "hub -bind <child>, <peer>" on the dongle's shell over the parent's session
// (the same COMMAND_REQUEST round trip ClockSync uses).
//
// Why: a BTP header has no destination, only source_id. TELEMETRY and
// TERMINAL sent down to a hub carry no target, so the dongle must be told out
// of band which robot each child means (bally_dongle's HubRegistry). Without
// the binding the dongle handles a child's traffic itself, silently: TERMINAL
// lands in its own shell and commands run on the dongle. The child's
// source_id comes from devices/device.h's hubChannelSourceId(), stable across
// relaunches.
//
// HubRegistry lives in RAM and bind() replaces in place, so every binding is
// re-sent on each new session. That is the normal path, not a retry.
class HubBinder : public QObject {
    Q_OBJECT

public:
    explicit HubBinder(BtpSession* session, ProtocolRouter* router, QObject* parent = nullptr);

    // Declares intent: this child device speaks to this robot. Held until
    // unbindChild(), and (re)sent to the dongle whenever a session is up.
    // Sending it twice with the same pair is harmless and costs one command.
    void bindChild(quint32 childSourceId, quint32 peerSourceId);
    // Drops the intent and, if a session is up, tells the dongle to forget it.
    void unbindChild(quint32 childSourceId);

public slots:
    // The dongle's identity, the COMMAND_REQUEST target (as in ClockSync).
    void onSessionEstablished(quint32 peerSourceId, quint32 peerBootId);
    void onSessionLost();

signals:
    // Same signature as Backend::statusMessage: BtpBackend forwards it as is.
    void statusMessage(const QString& text, int timeoutMs,
                       traceview::StatusSeverity severity = traceview::StatusSeverity::Info);

private slots:
    void onCommandFrameReceived(const traceview::BtpFrame& frame);

private:
    // Always 0x-prefixed: bally_dongle's parseSourceId() uses strtoul base 0,
    // which would read a bare "33445566" as decimal.
    static QString formatSourceId(quint32 sourceId);
    void sendShellCommand(const QString& commandLine, quint32 aboutChild);
    // (Re)issues every held binding. Called on each new session.
    void resendAll();

    BtpSession* m_session;

    // Private request identity, as in ClockSync.
    quint32 m_clientSourceId;
    quint32 m_clientBootId;
    quint32 m_nextSequence = 1;

    quint32 m_targetSourceId = 0;
    quint32 m_targetBootId = 0;

    // child_source_id -> peer_source_id, the intent this desktop holds.
    QHash<quint32, quint32> m_bindings;
    // sequence -> child_source_id, so a failed bind can name its device.
    QHash<quint32, quint32> m_inFlight;
};

}  // namespace traceview
